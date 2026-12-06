// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#include <boost/test/unit_test.hpp>

#include "ImageInfo.h"
#include "ImageMetadata.h"
#include "PageSequence.h"
#include "ProjectPages.h"

namespace {
std::vector<PageId> pageOrder(const ProjectPages& pages) {
  std::vector<PageId> ids;
  for (const PageInfo& page : pages.toPageSequence(PAGE_VIEW)) {
    ids.push_back(page.id());
  }
  return ids;
}
}  // namespace

BOOST_AUTO_TEST_SUITE(ProjectPagesOrderTestSuite)

BOOST_AUTO_TEST_CASE(layout_direction_decides_which_half_comes_first) {
  const ImageId first(QStringLiteral("spread-1.png"));
  const ImageId second(QStringLiteral("spread-2.png"));
  const ImageMetadata metadata(QSize(2000, 1400), Dpi(300, 300));
  const std::vector<ImageInfo> images{ImageInfo(first, metadata, 2, false, false),
                                      ImageInfo(second, metadata, 2, false, false)};
  ProjectPages pages(images, Qt::LeftToRight);

  const std::vector<PageId> ltr{PageId(first, PageId::LEFT_PAGE), PageId(first, PageId::RIGHT_PAGE),
                                PageId(second, PageId::LEFT_PAGE), PageId(second, PageId::RIGHT_PAGE)};
  BOOST_CHECK(pageOrder(pages) == ltr);

  int modifiedCount = 0;
  QObject::connect(&pages, &ProjectPages::modified, [&] { ++modifiedCount; });

  pages.setLayoutDirection(Qt::RightToLeft);
  BOOST_CHECK(pages.layoutDirection() == Qt::RightToLeft);
  const std::vector<PageId> rtl{PageId(first, PageId::RIGHT_PAGE), PageId(first, PageId::LEFT_PAGE),
                                PageId(second, PageId::RIGHT_PAGE), PageId(second, PageId::LEFT_PAGE)};
  BOOST_CHECK(pageOrder(pages) == rtl);
  BOOST_CHECK_EQUAL(modifiedCount, 1);

  // Setting the same direction again is not a modification.
  pages.setLayoutDirection(Qt::RightToLeft);
  BOOST_CHECK_EQUAL(modifiedCount, 1);
}

BOOST_AUTO_TEST_SUITE_END()
