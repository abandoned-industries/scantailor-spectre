// Copyright (C) 2019  Joseph Artsimovich <joseph.artsimovich@gmail.com>, 4lex4 <4lex49@zoho.com>
// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#include "ThumbnailPixmapCache.h"

#include <GrayImage.h>
#include <Scale.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QThread>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrent>
#include <atomic>
#include <boost/foreach.hpp>
#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/sequenced_index.hpp>
#include <boost/multi_index_container.hpp>

#include "AtomicFileOverwriter.h"
#include "BatchProcessingContext.h"
#include "ImageId.h"
#include "ImageLoader.h"
#include "OutOfMemoryHandler.h"
#include "PdfReader.h"
#include "RelinkablePath.h"

using namespace ::boost;
using namespace ::boost::multi_index;
using namespace imageproc;

class ThumbnailPixmapCache::Item {
 public:
  enum Status {
    /**
     * The background threaed hasn't touched it yet.
     */
    QUEUED,

    /**
     * The image is currently being loaded by a background
     * thread, or it has been loaded, but the main thread
     * hasn't yet received the loaded image, or it's currently
     * converting it to a pixmap.
     */
    IN_PROGRESS,

    /**
     * The image was loaded and then converted to a pixmap
     * by the main thread.
     */
    LOADED,

    /**
     * The image could not be loaded.
     */
    LOAD_FAILED
  };

  ImageId imageId;

  mutable QPixmap pixmap;

  /**< Guaranteed to be set if status is LOADED */

  mutable std::vector<std::weak_ptr<CompletionHandler>> completionHandlers;

  /**
   * The total image loading attempts (of any images) by
   * ThumbnailPixmapCache at the time of the creation of this item.
   * This information is used for request expiration.
   * \see ThumbnailLoadResult::REQUEST_EXPIRED
   */
  int precedingLoadAttempts;

  mutable Status status;

  /**
   * Set to true when recreateThumbnail() is called while a load is in progress.
   * When the load completes, the result is discarded and a reload is triggered.
   * Atomic because it's accessed from multiple threads (main thread sets it,
   * background thread reads it in processLoadResult).
   */
  mutable std::atomic<bool> needsReload{false};
  mutable bool rebuild = false;

  Item(const ImageId& imageId, int precedingLoadAttempts, Status st);

  Item(const Item& other);

 private:
  Item& operator=(const Item& other) = delete;  // Assignment is forbidden.
};


class ThumbnailPixmapCache::Impl : public QThread {
 public:
  Impl(const QString& thumbDir, const QSize& maxThumbSize, int maxCachedPixmaps, int expirationThreshold);

  ~Impl() override;

  void setThumbDir(const QString& thumbDir);

  const QSize& getMaxThumbSize() const;

  void setMaxThumbSize(const QSize& maxSize);

  Status request(const ImageId& imageId,
                 QPixmap& pixmap,
                 bool loadNow = false,
                 const std::weak_ptr<CompletionHandler>* completionHandler = nullptr,
                 bool rebuild = false);

  void ensureThumbnailExists(const ImageId& imageId, const QImage& image);

  void recreateThumbnail(const ImageId& imageId, const QImage& image);

 protected:
  void run() override;

  void customEvent(QEvent* e) override;

 private:
  class LoadResultEvent;
  class ItemsByKeyTag;
  class LoadQueueTag;
  class RemoveQueueTag;

  using Container = multi_index_container<
      Item,
      indexed_by<hashed_unique<tag<ItemsByKeyTag>, member<Item, ImageId, &Item::imageId>, std::hash<ImageId>>,
                 sequenced<tag<LoadQueueTag>>,
                 sequenced<tag<RemoveQueueTag>>>>;

  using ItemsByKey = Container::index<ItemsByKeyTag>::type;
  using LoadQueue = Container::index<LoadQueueTag>::type;
  using RemoveQueue = Container::index<RemoveQueueTag>::type;

  class BackgroundLoader : public QObject {
   public:
    explicit BackgroundLoader(Impl& owner);

   protected:
    void customEvent(QEvent* e) override;

   private:
    Impl& m_owner;
  };


  void backgroundProcessing();

  static QImage loadSaveThumbnail(const ImageId& imageId, const QString& thumbDir, const QSize& maxThumbSize,
                                  bool rebuild = false);

  static QImage loadThumbnailSource(const ImageId& imageId, const QSize& maxThumbSize);

  static QString getThumbFilePath(const ImageId& imageId, const QString& thumbDir, const QSize& maxThumbSize);

  static QString getThumbFilePathAlt(const ImageId& imageId, const QString& thumbDir, const QSize& maxThumbSize);

  static QImage makeThumbnail(const QImage& image, const QSize& maxThumbSize);

  void queuedToInProgress(const LoadQueue::iterator& lqIt);

  void postLoadResult(const LoadQueue::iterator& lqIt, const QImage& image, ThumbnailLoadResult::Status status);

  void processLoadResult(LoadResultEvent* result);

  void removeExcessLocked();

  void removeItemLocked(const RemoveQueue::iterator& it);

  void removeLoadedItemsLocked();

  void cachePixmapUnlocked(const ImageId& imageId, const QPixmap& pixmap);

  void cachePixmapLocked(const ImageId& imageId, const QPixmap& pixmap);

  mutable QMutex m_mutex;
  BackgroundLoader m_backgroundLoader;
  QThreadPool m_threadPool;  // Parallel thumbnail loading
  Container m_items;
  ItemsByKey& m_itemsByKey; /**< ImageId => Item mapping */

  /**
   * An "std::list"-like view of QUEUED items in the order they are
   * going to be loaded.  Actually the list contains all kinds of items,
   * but all QUEUED ones precede any others.  New QUEUED items are added
   * to the front of this list for purposes of request expiration.
   * \see ThumbnailLoadResult::REQUEST_EXPIRED
   */
  LoadQueue& m_loadQueue;

  /**
   * An "std::list"-like view of LOADED items in the order they are
   * going to be removed. Actually the list contains all kinds of items,
   * but all LOADED ones precede any others.  Note that we don't bother
   * removing items without a pixmap, which would be all except LOADED
   * items.  New LOADED items are added after the last LOADED item
   * already present in the list.
   */
  RemoveQueue& m_removeQueue;

  /**
   * An iterator of m_removeQueue that marks the end of LOADED items.
   */
  RemoveQueue::iterator m_endOfLoadedItems;

  QString m_thumbDir;
  QSize m_maxThumbSize;
  int m_maxCachedPixmaps;

  /**
   * \see ThumbnailPixmapCache::ThumbnailPixmapCache()
   */
  int m_expirationThreshold;

  int m_numQueuedItems;
  int m_numLoadedItems;

  /**
   * Total image loading attempts so far.  Used for request expiration.
   * \see ThumbnailLoadResult::REQUEST_EXPIRED
   */
  int m_totalLoadAttempts;

  bool m_threadStarted;
  bool m_shuttingDown;
};


class ThumbnailPixmapCache::Impl::LoadResultEvent : public QEvent {
 public:
  LoadResultEvent(const Impl::LoadQueue::iterator& lqIt, const QImage& image, ThumbnailLoadResult::Status status);

  ~LoadResultEvent() override;

  Impl::LoadQueue::iterator lqIter() const { return m_lqIter; }

  const QImage& image() const { return m_image; }

  void releaseImage() { m_image = QImage(); }

  ThumbnailLoadResult::Status status() const { return m_status; }

 private:
  Impl::LoadQueue::iterator m_lqIter;
  QImage m_image;
  ThumbnailLoadResult::Status m_status;
};


/*========================== ThumbnailPixmapCache ===========================*/

ThumbnailPixmapCache::ThumbnailPixmapCache(const QString& thumbDir,
                                           const QSize& maxThumbSize,
                                           const int maxCachedPixmaps,
                                           const int expirationThreshold)
    : m_impl(std::make_unique<Impl>(RelinkablePath::normalize(thumbDir),
                                    maxThumbSize,
                                    maxCachedPixmaps,
                                    expirationThreshold)) {}

ThumbnailPixmapCache::~ThumbnailPixmapCache() = default;

void ThumbnailPixmapCache::setThumbDir(const QString& thumbDir) {
  m_impl->setThumbDir(RelinkablePath::normalize(thumbDir));
}

ThumbnailPixmapCache::Status ThumbnailPixmapCache::loadFromCache(const ImageId& imageId, QPixmap& pixmap) {
  return m_impl->request(imageId, pixmap);
}

ThumbnailPixmapCache::Status ThumbnailPixmapCache::loadNow(const ImageId& imageId, QPixmap& pixmap) {
  return m_impl->request(imageId, pixmap, true);
}

ThumbnailPixmapCache::Status ThumbnailPixmapCache::loadRequest(
    const ImageId& imageId,
    QPixmap& pixmap,
    const std::weak_ptr<CompletionHandler>& completionHandler) {
  return m_impl->request(imageId, pixmap, false, &completionHandler);
}

void ThumbnailPixmapCache::ensureThumbnailExists(const ImageId& imageId, const QImage& image) {
  m_impl->ensureThumbnailExists(imageId, image);
}

void ThumbnailPixmapCache::rebuildThumbnail(const ImageId& imageId) {
  QPixmap unused;
  std::weak_ptr<CompletionHandler> handler;
  m_impl->request(imageId, unused, false, &handler, true);
}

void ThumbnailPixmapCache::recreateThumbnail(const ImageId& imageId, const QImage& image) {
  m_impl->recreateThumbnail(imageId, image);
}

void ThumbnailPixmapCache::setMaxThumbSize(const QSize& maxSize) {
  m_impl->setMaxThumbSize(maxSize);
}

const QSize& ThumbnailPixmapCache::getMaxThumbSize() const {
  return m_impl->getMaxThumbSize();
}

/*======================= ThumbnailPixmapCache::Impl ========================*/

ThumbnailPixmapCache::Impl::Impl(const QString& thumbDir,
                                 const QSize& maxThumbSize,
                                 const int maxCachedPixmaps,
                                 const int expirationThreshold)
    : m_backgroundLoader(*this),
      m_items(),
      m_itemsByKey(m_items.get<ItemsByKeyTag>()),
      m_loadQueue(m_items.get<LoadQueueTag>()),
      m_removeQueue(m_items.get<RemoveQueueTag>()),
      m_endOfLoadedItems(m_removeQueue.end()),
      m_thumbDir(thumbDir),
      m_maxThumbSize(maxThumbSize),
      m_maxCachedPixmaps(maxCachedPixmaps),
      m_expirationThreshold(expirationThreshold),
      m_numQueuedItems(0),
      m_numLoadedItems(0),
      m_totalLoadAttempts(0),
      m_threadStarted(false),
      m_shuttingDown(false) {
  // Note that QDir::mkdir() will fail if the parent directory,
  // that is $OUT/cache doesn't exist. We want that behaviour,
  // as otherwise when loading a project from a different machine,
  // a whole bunch of bogus directories would be created.
  QDir().mkdir(m_thumbDir);

  // Configure thread pool for parallel thumbnail loading
  // Use all available cores for maximum parallelism
  m_threadPool.setMaxThreadCount(QThread::idealThreadCount());

  m_backgroundLoader.moveToThread(this);
}

ThumbnailPixmapCache::Impl::~Impl() {
  {
    const QMutexLocker locker(&m_mutex);
    m_shuttingDown = true;
  }

  // Wait for all parallel thumbnail loads to complete
  m_threadPool.waitForDone();

  if (m_threadStarted) {
    quit();
    wait();
  }
}

void ThumbnailPixmapCache::Impl::setThumbDir(const QString& thumbDir) {
  QMutexLocker locker(&m_mutex);

  if (thumbDir == m_thumbDir) {
    return;
  }

  m_thumbDir = thumbDir;

  for (const Item& item : m_loadQueue) {
    // This trick will make all queued tasks to expire.
    m_totalLoadAttempts = std::max(m_totalLoadAttempts, item.precedingLoadAttempts + m_expirationThreshold + 1);
  }
}

ThumbnailPixmapCache::Status ThumbnailPixmapCache::Impl::request(
    const ImageId& imageId,
    QPixmap& pixmap,
    const bool loadNow,
    const std::weak_ptr<CompletionHandler>* completionHandler,
    bool rebuild) {
  assert(QCoreApplication::instance()->thread() == QThread::currentThread());

  QMutexLocker locker(&m_mutex);

  if (m_shuttingDown) {
    return LOAD_FAILED;
  }

  auto kIt = m_itemsByKey.find(imageId);
  if (rebuild && kIt != m_itemsByKey.end()) {
    if (kIt->status == Item::LOADED || kIt->status == Item::LOAD_FAILED) {
      removeItemLocked(m_items.project<RemoveQueueTag>(kIt));
      kIt = m_itemsByKey.end();
    } else {
      kIt->rebuild = true;
      if (kIt->status == Item::IN_PROGRESS) {
        kIt->needsReload = true;
      }
    }
  }
  if (kIt != m_itemsByKey.end()) {
    if (kIt->status == Item::LOADED) {
      pixmap = kIt->pixmap;

      // Move it after all other candidates for removal.
      const RemoveQueue::iterator rqIt(m_items.project<RemoveQueueTag>(kIt));
      m_removeQueue.relocate(m_endOfLoadedItems, rqIt);
      return LOADED;
    } else if (kIt->status == Item::LOAD_FAILED) {
      pixmap = kIt->pixmap;
      return LOAD_FAILED;
    }
  }

  if (loadNow) {
    const QString thumbDir(m_thumbDir);
    const QSize maxThumbSize(m_maxThumbSize);

    locker.unlock();

    pixmap = QPixmap::fromImage(loadSaveThumbnail(imageId, thumbDir, maxThumbSize));
    if (pixmap.isNull()) {
      return LOAD_FAILED;
    }

    cachePixmapUnlocked(imageId, pixmap);
    return LOADED;
  }

  if (!completionHandler) {
    return LOAD_FAILED;
  }

  if (kIt != m_itemsByKey.end()) {
    assert(kIt->status == Item::QUEUED || kIt->status == Item::IN_PROGRESS);
    kIt->completionHandlers.push_back(*completionHandler);

    if (kIt->status == Item::QUEUED) {
      // Because we've got a new request for this item,
      // we move it to the beginning of the load queue.
      // Note that we don't do it for IN_PROGRESS items,
      // because all QUEUED items must precede any other
      // items in the load queue.
      const LoadQueue::iterator lqIt(m_items.project<LoadQueueTag>(kIt));
      m_loadQueue.relocate(m_loadQueue.begin(), lqIt);
    }
    return QUEUED;
  }

  // Create a new item.
  const LoadQueue::iterator lqIt(m_loadQueue.push_front(Item(imageId, m_totalLoadAttempts, Item::QUEUED)).first);
  // Now our new item is at the beginning of the load queue and at the
  // end of the remove queue.

  assert(lqIt->status == Item::QUEUED);
  assert(lqIt->completionHandlers.empty());
  lqIt->rebuild = rebuild;

  if (m_endOfLoadedItems == m_removeQueue.end()) {
    m_endOfLoadedItems = m_items.project<RemoveQueueTag>(lqIt);
  }
  lqIt->completionHandlers.push_back(*completionHandler);

  if (m_numQueuedItems++ == 0) {
    if (m_threadStarted) {
      // Wake the background thread up.
      QCoreApplication::postEvent(&m_backgroundLoader, new QEvent(QEvent::User));
    } else {
      // Start the background thread.
      start();
      m_threadStarted = true;
    }
  }
  return QUEUED;
}  // ThumbnailPixmapCache::Impl::request

void ThumbnailPixmapCache::Impl::ensureThumbnailExists(const ImageId& imageId, const QImage& image) {
  if (m_shuttingDown) {
    return;
  }

  if (image.isNull()) {
    return;
  }

  QMutexLocker locker(&m_mutex);
  const QString thumbDir(m_thumbDir);
  const QSize maxThumbSize(m_maxThumbSize);
  locker.unlock();

  if (!QDir().mkpath(thumbDir)) {
    qWarning() << "ThumbnailPixmapCache: Failed to create thumbnail directory"
               << "dir=" << thumbDir
               << "image=" << imageId.filePath()
               << "page=" << imageId.zeroBasedPage();
    return;
  }

  const QString thumbFilePath(getThumbFilePath(imageId, thumbDir, m_maxThumbSize));
  if (QFile::exists(thumbFilePath)) {
    return;
  }

  const QImage thumbnail(makeThumbnail(image, maxThumbSize));

  AtomicFileOverwriter overwriter;
  QIODevice* iodev = overwriter.startWriting(thumbFilePath);
  if (iodev && thumbnail.save(iodev, "PNG")) {
    overwriter.commit();
  }
}

void ThumbnailPixmapCache::Impl::recreateThumbnail(const ImageId& imageId, const QImage& image) {
  if (m_shuttingDown) {
    return;
  }

  if (image.isNull()) {
    return;
  }

  QMutexLocker locker(&m_mutex);
  const QString thumbDir(m_thumbDir);
  const QSize maxThumbSize(m_maxThumbSize);
  locker.unlock();

  const QString thumbFilePath(getThumbFilePath(imageId, thumbDir, m_maxThumbSize));
  const QString altThumbFilePath(getThumbFilePathAlt(imageId, thumbDir, m_maxThumbSize));
  const QImage thumbnail(makeThumbnail(image, maxThumbSize));
  bool thumbWritten = false;

  if (QDir().mkpath(thumbDir)) {
    // Note that we may be called from multiple threads at the same time.
    AtomicFileOverwriter overwriter;
    QIODevice* iodev = overwriter.startWriting(thumbFilePath);
    if (iodev && thumbnail.save(iodev, "PNG")) {
      thumbWritten = overwriter.commit();
    } else {
      overwriter.abort();
    }
    if (!thumbWritten) {
      QIODevice* altIodev = overwriter.startWriting(altThumbFilePath);
      if (altIodev && thumbnail.save(altIodev, "PNG")) {
        thumbWritten = overwriter.commit();
      } else {
        overwriter.abort();
      }
    }
  } else {
    qWarning() << "ThumbnailPixmapCache: Failed to create thumbnail directory"
               << "dir=" << thumbDir
               << "image=" << imageId.filePath()
               << "page=" << imageId.zeroBasedPage();
  }

  if (!thumbWritten) {
    qWarning() << "ThumbnailPixmapCache: Failed to write thumbnail"
               << "primary=" << thumbFilePath
               << "fallback=" << altThumbFilePath
               << "image=" << imageId.filePath()
               << "page=" << imageId.zeroBasedPage();
  }

  ImageLoader::invalidate(thumbFilePath);
  ImageLoader::invalidate(altThumbFilePath);
  // Convert to pixmap for caching even if disk write failed.
  const QPixmap newPixmap = QPixmap::fromImage(thumbnail);

  const QMutexLocker locker2(&m_mutex);

  const ItemsByKey::iterator kIt(m_itemsByKey.find(imageId));
  if (kIt == m_itemsByKey.end()) {
    // Item not in cache - insert the new thumbnail directly
    cachePixmapLocked(imageId, newPixmap);
    return;
  }

  switch (kIt->status) {
    case Item::LOADED:
    case Item::LOAD_FAILED:
      // Remove old item and insert new one with fresh pixmap
      removeItemLocked(m_items.project<RemoveQueueTag>(kIt));
      cachePixmapLocked(imageId, newPixmap);
      break;
    case Item::QUEUED:
      // Fulfill existing listeners with the new pixels.
      cachePixmapLocked(imageId, newPixmap);
      break;
    case Item::IN_PROGRESS:
      // Background thread may have already loaded the old file.
      // Mark for reload so processLoadResult will discard and re-queue.
      kIt->needsReload = true;
      break;
  }
}  // ThumbnailPixmapCache::Impl::recreateThumbnail

void ThumbnailPixmapCache::Impl::run() {
  backgroundProcessing();
  exec();  // Wait for further processing requests (via custom events).
}

void ThumbnailPixmapCache::Impl::customEvent(QEvent* e) {
  processLoadResult(dynamic_cast<LoadResultEvent*>(e));
}

void ThumbnailPixmapCache::Impl::backgroundProcessing() {
  // This method is called from background thread when there are queued items.
  // We dispatch ALL queued items to the thread pool for parallel loading.

  // Collect items to process while holding the mutex
  struct LoadTask {
    LoadQueue::iterator lqIt;
    ImageId imageId;
    QString thumbDir;
    QSize maxThumbSize;
    bool expired;
    bool rebuild;
  };
  std::vector<LoadTask> tasks;

  {
    const QMutexLocker locker(&m_mutex);

    if (m_shuttingDown || m_items.empty()) {
      return;
    }

    // Collect all QUEUED items
    for (LoadQueue::iterator lqIt = m_loadQueue.begin(); lqIt != m_loadQueue.end(); ++lqIt) {
      if (lqIt->status != Item::QUEUED) {
        // All QUEUED items precede any other items in the load queue
        break;
      }

      LoadTask task;
      task.lqIt = lqIt;
      task.imageId = lqIt->imageId;
      task.thumbDir = m_thumbDir;
      task.maxThumbSize = m_maxThumbSize;
      task.rebuild = lqIt->rebuild;
      lqIt->rebuild = false;
      task.expired = !task.rebuild && (m_totalLoadAttempts - lqIt->precedingLoadAttempts > m_expirationThreshold);

      if (!task.expired) {
        ++m_totalLoadAttempts;
      }

      tasks.push_back(task);
    }

    // Mark all collected items as IN_PROGRESS
    for (auto& task : tasks) {
      queuedToInProgress(task.lqIt);
    }
  }  // mutex scope

  // Thumbnail generation is subordinate to page processing.  Restrict both
  // concurrency and scheduler priority while a batch occupies the main pool;
  // restore the normal policy for interactive thumbnail-only work.
  if (batch_processing::isActive()) {
    m_threadPool.setMaxThreadCount(2);
    m_threadPool.setThreadPriority(QThread::LowPriority);
  } else {
    m_threadPool.setMaxThreadCount(std::max(1, QThread::idealThreadCount()));
    m_threadPool.setThreadPriority(QThread::InheritPriority);
  }

  // Dispatch all tasks to thread pool for parallel execution
  for (const auto& task : tasks) {
    if (task.expired) {
      postLoadResult(task.lqIt, QImage(), ThumbnailLoadResult::REQUEST_EXPIRED);
      continue;
    }

    // Capture by value for thread safety
    LoadQueue::iterator lqIt = task.lqIt;
    ImageId imageId = task.imageId;
    QString thumbDir = task.thumbDir;
    QSize maxThumbSize = task.maxThumbSize;
    Impl* self = this;

    QtConcurrent::run(&m_threadPool, [self, lqIt, imageId, thumbDir, maxThumbSize, rebuild = task.rebuild]() {
      try {
        const QImage image(loadSaveThumbnail(imageId, thumbDir, maxThumbSize, rebuild));
        const ThumbnailLoadResult::Status status
            = image.isNull() ? ThumbnailLoadResult::LOAD_FAILED : ThumbnailLoadResult::LOADED;
        self->postLoadResult(lqIt, image, status);
      } catch (const std::bad_alloc&) {
        OutOfMemoryHandler::instance().handleOutOfMemorySituation();
      }
    });
  }
}  // ThumbnailPixmapCache::Impl::backgroundProcessing

QImage ThumbnailPixmapCache::Impl::loadSaveThumbnail(const ImageId& imageId,
                                                     const QString& thumbDir,
                                                     const QSize& maxThumbSize,
                                                     bool rebuild) {
  const QString thumbFilePath(getThumbFilePath(imageId, thumbDir, maxThumbSize));
  const QString altThumbFilePath(getThumbFilePathAlt(imageId, thumbDir, maxThumbSize));

  if (!rebuild) {
    QImage cached = ImageLoader::load(thumbFilePath, 0);
    if (cached.isNull()) {
      cached = ImageLoader::load(altThumbFilePath, 0);
    }
    if (!cached.isNull()) {
      return cached;
    }
  }
  if (rebuild) {
    ImageLoader::invalidate(thumbFilePath);
    ImageLoader::invalidate(altThumbFilePath);
    ImageLoader::invalidate(imageId.filePath());
  }
  const QImage image = loadThumbnailSource(imageId, maxThumbSize);
  if (image.isNull()) {
    return QImage();
  }

  const QImage thumbnail(makeThumbnail(image, maxThumbSize));
  if (QDir().mkpath(thumbDir)) {
    if (!thumbnail.save(thumbFilePath, "PNG")) {
      qWarning() << "ThumbnailPixmapCache: Failed to write thumbnail"
                 << "primary=" << thumbFilePath
                 << "image=" << imageId.filePath()
                 << "page=" << imageId.zeroBasedPage();
      if (!thumbnail.save(altThumbFilePath, "PNG")) {
        qWarning() << "ThumbnailPixmapCache: Failed to write thumbnail"
                   << "fallback=" << altThumbFilePath
                   << "image=" << imageId.filePath()
                   << "page=" << imageId.zeroBasedPage();
      }
    }
  } else {
    qWarning() << "ThumbnailPixmapCache: Failed to create thumbnail directory"
               << "dir=" << thumbDir
               << "image=" << imageId.filePath()
               << "page=" << imageId.zeroBasedPage();
  }
  return thumbnail;
}

QImage ThumbnailPixmapCache::Impl::loadThumbnailSource(const ImageId& imageId, const QSize& maxThumbSize) {
  const QString& filePath = imageId.filePath();

  // PDF pages are resolution independent, so render them directly at screen
  // resolution instead of paying the project's 300-600 DPI import cost.
  if (PdfReader::canRead(filePath)) {
    // 72 DPI comfortably covers the normal 200 px cache.  Keep unusually
    // high user-selected thumbnail quality useful without returning to source
    // import resolution.
    const int thumbnailRenderDpi = std::max(maxThumbSize.width(), maxThumbSize.height()) > 600 ? 144 : 72;
    return PdfReader::readImage(filePath, imageId.zeroBasedPage(), thumbnailRenderDpi);
  }

  // Qt's JPEG handler uses decoder-side downsampling for setScaledSize().
  // PNG also honors the requested output size and avoids retaining a
  // full-resolution source image in this thumbnail pipeline.
  if (imageId.zeroBasedPage() == 0) {
    QImageReader reader(filePath);
    const QByteArray format = reader.format().toLower();
    if (format == "jpeg" || format == "jpg" || format == "png") {
      const QSize sourceSize = reader.size();
      if (sourceSize.isValid()
          && (sourceSize.width() > maxThumbSize.width() || sourceSize.height() > maxThumbSize.height())) {
        QSize decodedSize(sourceSize);
        decodedSize.scale(maxThumbSize, Qt::KeepAspectRatio);
        reader.setScaledSize(decodedSize);
      }
      const QImage image = reader.read();
      if (!image.isNull()) {
        return image;
      }
    }
  }

  // TIFF and formats without a cheap reduced-resolution decode keep the
  // established full decode + high-quality scale path.
  return ImageLoader::load(imageId);
}

QString ThumbnailPixmapCache::Impl::getThumbFilePath(const ImageId& imageId,
                                                     const QString& thumbDir,
                                                     const QSize& maxThumbSize) {
  // Because a project may have several files with the same name (from
  // different directories), we add a hash of the original image path
  // to the thumbnail file name.
  const QString cacheVersionStr = QString::fromLatin1("v4");  // v4: truncate long names
  const QByteArray origPathHash = QCryptographicHash::hash(imageId.filePath().toUtf8(), QCryptographicHash::Md5)
                                      .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
  const QString origPathHashStr = QString::fromLatin1(origPathHash.data(), origPathHash.size());
  const QString thumbnailQualityStr = QChar('q') + QString::number(maxThumbSize.width());

  const QFileInfo origImgPath(imageId.filePath());
  QString baseName = origImgPath.completeBaseName();

  // Truncate base name if needed to keep total filename under 255 chars
  // (macOS/HFS+ filename limit). QTemporaryFile adds 6 chars for atomic writes.
  // Fixed parts: _pageNNNN_v4_HASH(22)_qNNN.png = ~45 chars, plus 6 for temp = 51
  // Max base name: 255 - 51 = 204. Use 180 for safety margin.
  const int maxBaseNameLen = 180;
  if (baseName.length() > maxBaseNameLen) {
    baseName = baseName.left(maxBaseNameLen);
  }

  QString thumbFilePath(thumbDir);
  thumbFilePath += QChar('/');
  thumbFilePath += baseName;
  thumbFilePath += QChar('_');
  thumbFilePath += QString::number(imageId.zeroBasedPage());
  thumbFilePath += QChar('_');
  thumbFilePath += cacheVersionStr;
  thumbFilePath += QChar('_');
  thumbFilePath += origPathHashStr;
  thumbFilePath += QChar('_');
  thumbFilePath += thumbnailQualityStr;
  thumbFilePath += QString::fromLatin1(".png");
  return thumbFilePath;
}

QString ThumbnailPixmapCache::Impl::getThumbFilePathAlt(const ImageId& imageId,
                                                        const QString& thumbDir,
                                                        const QSize& maxThumbSize) {
  const QString cacheVersionStr = QString::fromLatin1("v4s");  // short filename fallback
  const QByteArray origPathHash = QCryptographicHash::hash(imageId.filePath().toUtf8(), QCryptographicHash::Md5)
                                      .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
  const QString origPathHashStr = QString::fromLatin1(origPathHash.data(), origPathHash.size());
  const QString thumbnailQualityStr = QChar('q') + QString::number(maxThumbSize.width());

  QString thumbFilePath(thumbDir);
  thumbFilePath += QChar('/');
  thumbFilePath += QString::fromLatin1("thumb");
  thumbFilePath += QChar('_');
  thumbFilePath += QString::number(imageId.zeroBasedPage());
  thumbFilePath += QChar('_');
  thumbFilePath += cacheVersionStr;
  thumbFilePath += QChar('_');
  thumbFilePath += origPathHashStr;
  thumbFilePath += QChar('_');
  thumbFilePath += thumbnailQualityStr;
  thumbFilePath += QString::fromLatin1(".png");
  return thumbFilePath;
}

QImage ThumbnailPixmapCache::Impl::makeThumbnail(const QImage& image, const QSize& maxThumbSize) {
  if ((image.width() < maxThumbSize.width()) && (image.height() < maxThumbSize.height())) {
    return image;
  }

  QSize toSize(image.size());
  toSize.scale(maxThumbSize, Qt::KeepAspectRatio);

  if ((image.format() == QImage::Format_Indexed8) && image.isGrayscale()) {
    // This will be faster than QImage::scale().
    return scaleToGray(GrayImage(image), toSize);
  }

  // For 1-bit (mono) images, convert to grayscale first before smooth scaling.
  // Direct smooth scaling of B&W text pages makes them appear nearly white
  // because anti-aliasing averages the thin black lines with the white background.
  if (image.format() == QImage::Format_Mono || image.format() == QImage::Format_MonoLSB) {
    QImage grayscale = image.convertToFormat(QImage::Format_Grayscale8);
    return grayscale.scaled(toSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }

  return image.scaled(toSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

void ThumbnailPixmapCache::Impl::queuedToInProgress(const LoadQueue::iterator& lqIt) {
  assert(lqIt->status == Item::QUEUED);
  lqIt->status = Item::IN_PROGRESS;

  assert(m_numQueuedItems > 0);
  --m_numQueuedItems;

  // Move it item to the end of load queue.
  // The point is to keep QUEUED items before any others.
  m_loadQueue.relocate(m_loadQueue.end(), lqIt);

  // Going from QUEUED to IN_PROGRESS doesn't require
  // moving it in the remove queue, as we only remove
  // LOADED items.
}

void ThumbnailPixmapCache::Impl::postLoadResult(const LoadQueue::iterator& lqIt,
                                                const QImage& image,
                                                const ThumbnailLoadResult::Status status) {
  auto* e = new LoadResultEvent(lqIt, image, status);
  QCoreApplication::postEvent(this, e);
}

void ThumbnailPixmapCache::Impl::processLoadResult(LoadResultEvent* result) {
  assert(QCoreApplication::instance()->thread() == QThread::currentThread());

  QPixmap pixmap(QPixmap::fromImage(result->image()));
  result->releaseImage();

  std::vector<std::weak_ptr<CompletionHandler>> completionHandlers;

  {
    const QMutexLocker locker(&m_mutex);

    if (m_shuttingDown) {
      return;
    }

    const LoadQueue::iterator lqIt(result->lqIter());
    const RemoveQueue::iterator rqIt(m_items.project<RemoveQueueTag>(lqIt));

    const Item& item = *lqIt;

    if ((result->status() == ThumbnailLoadResult::LOADED) && pixmap.isNull()) {
      // That's a special case caused by cachePixmapLocked().
      assert(!item.pixmap.isNull());
    } else {
      item.pixmap = pixmap;
    }
    if (item.needsReload) {
      // Preserve all listeners, even if a superseded request failed or expired.
      item.needsReload = false;
      item.pixmap = QPixmap();
      item.status = Item::QUEUED;
      ++m_numQueuedItems;
      m_loadQueue.relocate(m_loadQueue.begin(), lqIt);
      QCoreApplication::postEvent(&m_backgroundLoader, new QEvent(QEvent::User));
      return;
    }
    item.completionHandlers.swap(completionHandlers);

    if (result->status() == ThumbnailLoadResult::LOADED) {
      removeExcessLocked();
      item.status = Item::LOADED;
      ++m_numLoadedItems;
      m_removeQueue.relocate(m_endOfLoadedItems, rqIt);
      m_loadQueue.relocate(m_loadQueue.end(), lqIt);
    } else if (result->status() == ThumbnailLoadResult::LOAD_FAILED) {
      // We keep items that failed to load, as they are cheap
      // to keep and helps us avoid trying to load them
      // again and again.

      item.status = Item::LOAD_FAILED;

      // Move to the end of load queue.
      m_loadQueue.relocate(m_loadQueue.end(), lqIt);
    } else {
      assert(result->status() == ThumbnailLoadResult::REQUEST_EXPIRED);

      // Just remove it.
      removeItemLocked(rqIt);
    }
  }  // mutex scope
  // Notify listeners.
  const ThumbnailLoadResult loadResult(result->status(), pixmap);
  using WeakHandler = std::weak_ptr<CompletionHandler>;
  for (const WeakHandler& wh : completionHandlers) {
    const std::shared_ptr<CompletionHandler> sh(wh.lock());
    if (sh) {
      (*sh)(loadResult);
    }
  }
}  // ThumbnailPixmapCache::Impl::processLoadResult

void ThumbnailPixmapCache::Impl::removeExcessLocked() {
  if (m_numLoadedItems >= m_maxCachedPixmaps) {
    assert(m_numLoadedItems > 0);
    assert(!m_removeQueue.empty());
    assert(m_removeQueue.front().status == Item::LOADED);
    removeItemLocked(m_removeQueue.begin());
  }
}

void ThumbnailPixmapCache::Impl::removeItemLocked(const RemoveQueue::iterator& it) {
  switch (it->status) {
    case Item::QUEUED:
      assert(m_numQueuedItems > 0);
      --m_numQueuedItems;
      break;
    case Item::LOADED:
      assert(m_numLoadedItems > 0);
      --m_numLoadedItems;
      break;
    default:;
  }

  if (m_endOfLoadedItems == it) {
    ++m_endOfLoadedItems;
  }

  m_removeQueue.erase(it);
}

void ThumbnailPixmapCache::Impl::removeLoadedItemsLocked() {
  if (m_numLoadedItems == 0) {
    return;
  }

  for (auto it = m_removeQueue.begin(); it != m_removeQueue.end();) {
    if (it->status == Item::LOADED) {
      it = m_removeQueue.erase(it);
    } else {
      ++it;
    }
  }

  m_numLoadedItems = 0;
  m_endOfLoadedItems = m_removeQueue.end();
}

void ThumbnailPixmapCache::Impl::cachePixmapUnlocked(const ImageId& imageId, const QPixmap& pixmap) {
  const QMutexLocker locker(&m_mutex);
  cachePixmapLocked(imageId, pixmap);
}

void ThumbnailPixmapCache::Impl::cachePixmapLocked(const ImageId& imageId, const QPixmap& pixmap) {
  if (m_shuttingDown) {
    return;
  }

  const Item::Status newStatus = pixmap.isNull() ? Item::LOAD_FAILED : Item::LOADED;

  // Check if such item already exists.
  const ItemsByKey::iterator kIt(m_itemsByKey.find(imageId));
  if (kIt == m_itemsByKey.end()) {
    // Existing item not found.

    // Maybe remove an older item.
    removeExcessLocked();

    // Insert our new item.
    const RemoveQueue::iterator rqIt(
        m_removeQueue.insert(m_endOfLoadedItems, Item(imageId, m_totalLoadAttempts, newStatus)).first);
    // Our new item is now after all LOADED items in the
    // remove queue and at the end of the load queue.
    if (newStatus == Item::LOAD_FAILED) {
      --m_endOfLoadedItems;
    }

    rqIt->pixmap = pixmap;

    if (newStatus == Item::LOADED) {
      ++m_numLoadedItems;
    }
    assert(rqIt->completionHandlers.empty());
    return;
  }

  switch (kIt->status) {
    case Item::LOADED:
      // There is no point in replacing LOADED items.
    case Item::IN_PROGRESS:
      // It's unsafe to touch IN_PROGRESS items.
      return;
    default:
      break;
  }

  if ((newStatus == Item::LOADED) && (kIt->status == Item::QUEUED)) {
    // Not so fast.  We can't go from QUEUED to LOADED directly.
    // Well, maybe we can, but we'd have to invoke the completion
    // handlers right now.  We'd rather do it asynchronously,
    // so let's transition it to IN_PROGRESS and send
    // a LoadResultEvent asynchronously.

    assert(!kIt->completionHandlers.empty());

    const LoadQueue::iterator lqIt(m_items.project<LoadQueueTag>(kIt));

    lqIt->pixmap = pixmap;
    queuedToInProgress(lqIt);
    postLoadResult(lqIt, QImage(), ThumbnailLoadResult::LOADED);
    return;
  }

  assert(kIt->status == Item::LOAD_FAILED);

  kIt->status = newStatus;
  kIt->pixmap = pixmap;

  if (newStatus == Item::LOADED) {
    const RemoveQueue::iterator rqIt(m_items.project<RemoveQueueTag>(kIt));
    m_removeQueue.relocate(m_endOfLoadedItems, rqIt);
    ++m_numLoadedItems;
  }
}  // ThumbnailPixmapCache::Impl::cachePixmapLocked

const QSize& ThumbnailPixmapCache::Impl::getMaxThumbSize() const {
  return m_maxThumbSize;
}

void ThumbnailPixmapCache::Impl::setMaxThumbSize(const QSize& maxSize) {
  const QMutexLocker locker(&m_mutex);

  removeLoadedItemsLocked();
  m_maxThumbSize = maxSize;
}

/*====================== ThumbnailPixmapCache::Item =========================*/

ThumbnailPixmapCache::Item::Item(const ImageId& imageId, const int precedingLoadAttempts, const Status st)
    : imageId(imageId), precedingLoadAttempts(precedingLoadAttempts), status(st) {}

ThumbnailPixmapCache::Item::Item(const Item& other)
    : imageId(other.imageId),
      pixmap(other.pixmap),
      completionHandlers(other.completionHandlers),
      precedingLoadAttempts(other.precedingLoadAttempts),
      status(other.status),
      needsReload(other.needsReload.load()) {}

/*=============== ThumbnailPixmapCache::Impl::LoadResultEvent ===============*/

ThumbnailPixmapCache::Impl::LoadResultEvent::LoadResultEvent(const Impl::LoadQueue::iterator& lqIt,
                                                             const QImage& image,
                                                             const ThumbnailLoadResult::Status status)
    : QEvent(QEvent::User), m_lqIter(lqIt), m_image(image), m_status(status) {}

ThumbnailPixmapCache::Impl::LoadResultEvent::~LoadResultEvent() = default;

/*================== ThumbnailPixmapCache::BackgroundLoader =================*/

ThumbnailPixmapCache::Impl::BackgroundLoader::BackgroundLoader(Impl& owner) : m_owner(owner) {}

void ThumbnailPixmapCache::Impl::BackgroundLoader::customEvent(QEvent*) {
  m_owner.backgroundProcessing();
}
