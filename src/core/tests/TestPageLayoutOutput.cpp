#include <BinaryThreshold.h>
#include <FilterData.h>
#include <ImageId.h>
#include <ImageSettings.h>
#include <NullTaskStatus.h>
#include <PageId.h>

#include <QImage>
#include <QTemporaryDir>
#include <ImageLoader.h>
#include <ThumbnailPixmapCache.h>
#include "filters/output/Task.h"
#include <QLinearGradient>
#include <QPainter>
#include <QPolygonF>
#include <QDomDocument>
#include <boost/test/unit_test.hpp>

#include "filters/output/DepthPerception.h"
#include "filters/output/BlackWhiteOptions.h"
#include "filters/output/OutputGenerator.h"
#include "filters/output/OutputImageParams.h"
#include "filters/output/Params.h"
#include "filters/output/Settings.h"
#include "filters/page_layout/Alignment.h"
#include "filters/page_layout/Params.h"
#include "filters/page_layout/Settings.h"
#include "filters/page_layout/Utils.h"

namespace {

struct RenderedPage {
  QImage image;
  QRect contentRect;
};

FilterData makeData(const QSize& size) {
  QImage image(size, QImage::Format_RGB32);
  image.fill(Qt::white);
  image.setDotsPerMeterX(11811);
  image.setDotsPerMeterY(11811);
  FilterData data(image);
  data.updateImageParams(
      ImageSettings::PageParams(imageproc::BinaryThreshold(128), true));
  return data;
}

RenderedPage renderPage(const FilterData& data,
                        const PageId& pageId,
                        const QRectF& contentRect,
                        const page_layout::Settings& layoutSettings) {
  const std::unique_ptr<page_layout::Params> layoutParams(
      layoutSettings.getPageParams(pageId));
  BOOST_REQUIRE(layoutParams);

  const QRectF adaptedContentRect(
      page_layout::Utils::adaptContentRect(data.xform(), contentRect));
  const QPolygonF contentRectPhys(
      data.xform().transformBack().map(adaptedContentRect));
  const QPolygonF pageRectPhys(page_layout::Utils::calcPageRectPhys(
      data.xform(), contentRectPhys, *layoutParams,
      layoutSettings.getAggregateHardSizeMM()));

  ImageTransformation outputXform(data.xform());
  outputXform.setPostCropArea(page_layout::Utils::shiftToRoundedOrigin(
      outputXform.transform().map(pageRectPhys)));
  outputXform.postScaleToDpi(Dpi(300, 300));

  auto outputSettings = std::make_shared<output::Settings>();
  output::Params outputParams;
  outputParams.setOutputDpi(Dpi(300, 300));
  outputParams.setDespeckleLevel(0.0);
  output::ColorParams colorParams(outputParams.colorParams());
  colorParams.setColorMode(output::BLACK_AND_WHITE);
  outputParams.setColorParams(colorParams);
  outputSettings->setParams(pageId, outputParams);

  const output::OutputGenerator generator(outputXform, contentRectPhys);
  ZoneSet pictureZones;
  const ZoneSet fillZones;
  dewarping::DistortionModel distortionModel;
  NullTaskStatus status;
  std::unique_ptr<output::OutputImage> rendered(generator.process(
      status, FilterData(data, outputXform), pictureZones, fillZones,
      distortionModel, output::DepthPerception(), nullptr, nullptr, nullptr,
      pageId, outputSettings));
  BOOST_REQUIRE(rendered);
  return {rendered->toImage(), generator.outputContentRect()};
}

QImage renderBorderedOtsuPage(bool blackOnWhite, bool lowContrast = false) {
  const QSize imageSize(1000, 1400);
  const QRect pageImageRect(100, 50, 800, 1300);
  const QRect textRect(360, 240, 280, 100);

  QImage image(imageSize, QImage::Format_RGB32);
  image.fill(Qt::white);
  {
    QPainter painter(&image);
    if (lowContrast) {
      QLinearGradient paperGradient(pageImageRect.topLeft(), pageImageRect.topRight());
      paperGradient.setColorAt(0.0, QColor(150, 150, 150));
      paperGradient.setColorAt(1.0, QColor(180, 180, 180));
      painter.fillRect(pageImageRect, paperGradient);
      painter.fillRect(textRect, QColor(125, 125, 125));
    } else {
      painter.fillRect(pageImageRect, QColor(158, 149, 131));
      painter.fillRect(textRect, QColor(45, 40, 35));
    }
  }
  image.setDotsPerMeterX(11811);
  image.setDotsPerMeterY(11811);

  FilterData data(image);
  data.updateImageParams(
      ImageSettings::PageParams(imageproc::BinaryThreshold(128), blackOnWhite));
  const PageId pageId(ImageId(
      blackOnWhite ? QStringLiteral("white-border-title-page")
                   : QStringLiteral("white-border-inverted-polarity-page"),
      1));

  ImageTransformation outputXform(data.xform());
  outputXform.setPostCropArea(outputXform.resultingRect());
  outputXform.postScaleToDpi(Dpi(300, 300));
  // Auto Process preserves sparse-page layout by making content equal the
  // full PDF canvas.  This deliberately includes both the beige scan and its
  // white matte, matching the production failure.
  const QPolygonF fullPdfCanvasPhys(
      data.xform().transformBack().map(QRectF(image.rect())));

  auto outputSettings = std::make_shared<output::Settings>();
  output::Params outputParams;
  outputParams.setOutputDpi(Dpi(300, 300));
  outputParams.setDespeckleLevel(0.0);
  outputParams.setBlackOnWhite(blackOnWhite);
  output::ColorParams colorParams(outputParams.colorParams());
  colorParams.setColorMode(output::BLACK_AND_WHITE);
  output::BlackWhiteOptions bwOptions(colorParams.blackWhiteOptions());
  bwOptions.setBinarizationMethod(output::T_OTSU);
  colorParams.setBlackWhiteOptions(bwOptions);
  outputParams.setColorParams(colorParams);
  outputSettings->setParams(pageId, outputParams);

  const output::OutputGenerator generator(outputXform, fullPdfCanvasPhys);
  ZoneSet pictureZones;
  const ZoneSet fillZones;
  dewarping::DistortionModel distortionModel;
  NullTaskStatus status;
  std::unique_ptr<output::OutputImage> rendered(generator.process(
      status, FilterData(data, outputXform), pictureZones, fillZones,
      distortionModel, output::DepthPerception(), nullptr, nullptr, nullptr,
      pageId, outputSettings));
  BOOST_REQUIRE(rendered);
  return rendered->toImage();
}

}  // namespace

BOOST_AUTO_TEST_SUITE(PageLayoutOutputTestSuite)

BOOST_AUTO_TEST_CASE(match_size_renders_equal_margin_inclusive_canvases) {
  const FilterData firstData(makeData(QSize(1000, 1400)));
  const FilterData secondData(makeData(QSize(920, 1320)));
  const PageId firstId(ImageId(QStringLiteral("first"), 1));
  const PageId secondId(ImageId(QStringLiteral("second"), 1));
  const QRectF firstPage(firstData.xform().resultingRect());
  const QRectF secondPage(secondData.xform().resultingRect());
  const QRectF firstContent(120, 150, 710, 1010);
  const QRectF secondContent(90, 170, 680, 940);
  const Margins hardMargins(10.0, 12.0, 14.0, 16.0);
  const page_layout::Alignment alignment(
      page_layout::Alignment::TOP, page_layout::Alignment::LEFT);

  page_layout::Settings layoutSettings;
  layoutSettings.setPageParams(
      firstId,
      page_layout::Params(
          hardMargins, firstPage, firstContent,
          page_layout::Utils::calcRectSizeMM(firstData.xform(), firstContent),
          alignment, false, false));
  layoutSettings.setPageParams(
      secondId,
      page_layout::Params(
          hardMargins, secondPage, secondContent,
          page_layout::Utils::calcRectSizeMM(secondData.xform(), secondContent),
          alignment, false, false));

  const RenderedPage first(renderPage(
      firstData, firstId, firstContent, layoutSettings));
  const RenderedPage second(renderPage(
      secondData, secondId, secondContent, layoutSettings));

  BOOST_CHECK(first.image.size() == second.image.size());
  BOOST_CHECK(first.image.width() > first.contentRect.width());
  BOOST_CHECK(first.image.height() > first.contentRect.height());
  BOOST_CHECK(second.image.width() > second.contentRect.width());
  BOOST_CHECK(second.image.height() > second.contentRect.height());

  // TOP / LEFT keeps the hard top and left margins fixed while aggregate
  // match-size space is added to the bottom and right.
  BOOST_CHECK_SMALL(first.contentRect.left() - second.contentRect.left(), 1);
  BOOST_CHECK_SMALL(first.contentRect.top() - second.contentRect.top(), 1);
}

BOOST_AUTO_TEST_CASE(otsu_refines_dominant_beige_leaf_on_full_pdf_canvas) {
  const QSize imageSize(1000, 1400);
  const QRect pageImageRect(100, 50, 800, 1300);
  const QRect textRect(360, 240, 280, 100);
  const QImage result(renderBorderedOtsuPage(true));
  BOOST_REQUIRE(result.size() == imageSize);
  BOOST_CHECK_GT(qGray(result.pixel(pageImageRect.center().x(), pageImageRect.bottom() - 100)), 240);
  BOOST_CHECK_LT(qGray(result.pixel(textRect.center())), 15);
  BOOST_CHECK_GT(qGray(result.pixel(20, imageSize.height() / 2)), 240);
}

BOOST_AUTO_TEST_CASE(otsu_refines_dominant_beige_leaf_with_inverted_polarity) {
  const QSize imageSize(1000, 1400);
  const QRect pageImageRect(100, 50, 800, 1300);
  const QRect textRect(360, 240, 280, 100);
  const QImage result(renderBorderedOtsuPage(false));
  BOOST_REQUIRE(result.size() == imageSize);
  BOOST_CHECK_GT(qGray(result.pixel(pageImageRect.center().x(), pageImageRect.bottom() - 100)), 240);
  BOOST_CHECK_LT(qGray(result.pixel(textRect.center())), 15);
  BOOST_CHECK_GT(qGray(result.pixel(20, imageSize.height() / 2)), 240);
}

BOOST_AUTO_TEST_CASE(normalization_models_low_contrast_leaf_inside_white_matte) {
  const QSize imageSize(1000, 1400);
  const QRect pageImageRect(100, 50, 800, 1300);
  const QRect textRect(360, 240, 280, 100);
  const QImage result(renderBorderedOtsuPage(true, true));
  BOOST_REQUIRE(result.size() == imageSize);
  BOOST_CHECK_GT(qGray(result.pixel(pageImageRect.left() + 100,
                                   pageImageRect.bottom() - 100)), 240);
  BOOST_CHECK_GT(qGray(result.pixel(pageImageRect.right() - 100,
                                   pageImageRect.bottom() - 100)), 240);
  BOOST_CHECK_LT(qGray(result.pixel(textRect.center())), 15);
}

BOOST_AUTO_TEST_CASE(output_render_version_invalidates_legacy_cache) {
  const QSize imageSize(1000, 1400);
  ImageTransformation xform(QRectF(QPointF(0, 0), imageSize), Dpi(300, 300));
  const output::OutputImageParams current(
      imageSize, QRect(QPoint(0, 0), imageSize), xform, Dpi(300, 300),
      output::ColorParams(), output::SplittingOptions(), output::DewarpingOptions(),
      dewarping::DistortionModel(), output::DepthPerception(), 0.0,
      output::PictureShapeOptions(), output::OutputProcessingParams(), true);

  QDomDocument doc;
  QDomElement currentElement(current.toXml(doc, QStringLiteral("output-image-params")));
  const output::OutputImageParams roundTrip(currentElement);
  BOOST_CHECK(current.matches(roundTrip));

  currentElement.removeAttribute(QStringLiteral("renderVersion"));
  const output::OutputImageParams legacy(currentElement);
  BOOST_CHECK(!current.matches(legacy));
}

BOOST_AUTO_TEST_CASE(manual_mode_changes_rerender_saved_pixels_and_keep_page_boundaries) {
  QTemporaryDir dir;
  BOOST_REQUIRE(dir.isValid());
  QImage src(400, 400, QImage::Format_RGB32);
  src.setDotsPerMeterX(11811);
  src.setDotsPerMeterY(11811);
  src.fill(Qt::white);
  {
    QPainter painter(&src);
    painter.fillRect(QRect(25, 20, 60, 40), Qt::red);    // Above the content box.
    painter.fillRect(QRect(60, 150, 90, 100), Qt::blue);
    painter.fillRect(QRect(235, 10, 60, 40), Qt::black);  // Other side of split.
  }
  const QString source = dir.filePath("synthetic-edges.png");
  BOOST_REQUIRE(src.save(source));
  const PageId id{ImageId(source)};
  auto names = std::make_shared<FileNameDisambiguator>();
  names->registerFile(source);
  OutputFileNameGenerator files(names, dir.path(), Qt::LeftToRight);
  auto cache = std::make_shared<ThumbnailPixmapCache>(dir.filePath("cache"), QSize(128, 128), 20, 20);
  auto settings = std::make_shared<output::Settings>();
  output::Params params;
  params.setOutputDpi(Dpi(300, 300));
  auto color = params.colorParams();
  auto common = color.colorCommonOptions();
  common.setFillMargins(true);
  common.setFillOffcut(false);
  common.setFillingColor(output::FILL_WHITE);
  color.setColorCommonOptions(common);
  params.setColorParams(color);
  settings->setParams(id, params);

  const FilterData input(src);
  ImageTransformation xform(input.xform());
  QPolygonF split;
  split << QPointF(0, 0) << QPointF(190, 0) << QPointF(300, 400) << QPointF(0, 400) << QPointF(0, 0);
  xform.setPreCropArea(split);
  const FilterData page(input, xform);
  const QPolygonF content(QRectF(40, 100, 130, 210));
  output::Task task(nullptr, settings, cache, id, files, output::TAB_OUTPUT, true, false);
  auto render = [&](output::ColorMode mode, bool pass, bool preserve) {
    settings->setUserColorMode(id, mode);
    auto processing = settings->getOutputProcessingParams(id);
    processing.setPassThrough(pass);
    processing.setPreserveFullPage(preserve);
    settings->setOutputProcessingParams(id, processing);
    task.process(NullTaskStatus(), page, content);
    ImageLoader::invalidate(files.filePathFor(id));
    return ImageLoader::load(files.filePathFor(id));
  };
  QImage cropped = render(output::COLOR, false, false);
  BOOST_REQUIRE(!cropped.isNull());
  BOOST_CHECK_GT(qGray(cropped.pixel(50, 40)), 245);
  for (bool pass : {false, true}) {
    QImage rgb = render(output::COLOR, pass, !pass);
    BOOST_REQUIRE(rgb.size() == QSize(300, 400));
    BOOST_CHECK(!rgb.allGray());
    BOOST_CHECK_LT(qGray(rgb.pixel(50, 40)), 180);
    BOOST_CHECK_GT(qGray(rgb.pixel(260, 30)), 245);
    QImage gray = render(output::GRAYSCALE, pass, !pass);
    BOOST_REQUIRE(gray.size() == rgb.size());
    BOOST_CHECK(gray.allGray());
    BOOST_CHECK_EQUAL(gray.depth(), 8);
    BOOST_CHECK_LT(qGray(gray.pixel(50, 40)), 180);
    BOOST_CHECK_GT(qGray(gray.pixel(260, 30)), 245);
    BOOST_CHECK(settings->getOutputProcessingParams(id).passThrough() == pass);
  }
  BOOST_CHECK_GT(qGray(render(output::GRAYSCALE, false, false).pixel(50, 40)), 245);
}

BOOST_AUTO_TEST_CASE(preserve_full_page_round_trips_and_invalidates_output) {
  QDomDocument doc;
  output::OutputProcessingParams old(doc.createElement("processing-params"));
  BOOST_CHECK(!old.preserveFullPage());
  auto preserved = old;
  preserved.setPreserveFullPage(true);
  const output::OutputProcessingParams restored(preserved.toXml(doc, "processing-params"));
  BOOST_CHECK(restored == preserved);
  BOOST_CHECK(restored != old);
}

BOOST_AUTO_TEST_SUITE_END()
