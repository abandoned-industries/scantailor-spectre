// Copyright (C) 2026 ScanTailor Spectre contributors
// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

// Reading direction (left-to-right vs right-to-left book order).
//  - ProjectPages: for a two-page spread the PAGE_VIEW sequence yields the
//    right sub-page before the left one when the project is RTL, and the
//    left one first for LTR.
//  - OutputFileNameGenerator: the numeric sub-page suffix (_1/_2) follows the
//    reading direction while the L/R letter always names the physical half.

#include <OutputFileNameGenerator.h>
#include <ProjectPages.h>

#include <QSize>
#include <boost/test/unit_test.hpp>
#include <memory>
#include <vector>

#include "Dpi.h"
#include "FileNameDisambiguator.h"
#include "ImageId.h"
#include "ImageInfo.h"
#include "ImageMetadata.h"
#include "PageId.h"
#include "PageInfo.h"
#include "PageSequence.h"

namespace Tests {
namespace {

const char* const kSpreadPath = "/scans/spread.png";
const char* const kSinglePath = "/scans/single.png";

std::shared_ptr<ProjectPages> makePages(const Qt::LayoutDirection direction) {
  const ImageMetadata single(QSize(1000, 1400), Dpi(300, 300));
  const ImageMetadata spread(QSize(2000, 1400), Dpi(300, 300));
  const std::vector<ImageInfo> images{
      ImageInfo(ImageId(kSinglePath, 0), single, 1, false, false),
      ImageInfo(ImageId(kSpreadPath, 0), spread, 2, false, false),
  };
  return std::make_shared<ProjectPages>(images, direction);
}

}  // namespace

BOOST_AUTO_TEST_SUITE(ReadingDirectionTestSuite)

BOOST_AUTO_TEST_CASE(ltr_spread_yields_left_then_right) {
  const auto pages = makePages(Qt::LeftToRight);
  BOOST_CHECK(pages->layoutDirection() == Qt::LeftToRight);

  const PageSequence seq = pages->toPageSequence(PAGE_VIEW);
  BOOST_REQUIRE_EQUAL(seq.numPages(), 3u);
  BOOST_CHECK(seq.pageAt(0).id().subPage() == PageId::SINGLE_PAGE);
  BOOST_CHECK(seq.pageAt(1).id().subPage() == PageId::LEFT_PAGE);
  BOOST_CHECK(seq.pageAt(2).id().subPage() == PageId::RIGHT_PAGE);
}

BOOST_AUTO_TEST_CASE(rtl_spread_yields_right_then_left) {
  const auto pages = makePages(Qt::RightToLeft);
  BOOST_CHECK(pages->layoutDirection() == Qt::RightToLeft);

  const PageSequence seq = pages->toPageSequence(PAGE_VIEW);
  BOOST_REQUIRE_EQUAL(seq.numPages(), 3u);
  BOOST_CHECK(seq.pageAt(0).id().subPage() == PageId::SINGLE_PAGE);
  BOOST_CHECK(seq.pageAt(1).id().subPage() == PageId::RIGHT_PAGE);
  BOOST_CHECK(seq.pageAt(2).id().subPage() == PageId::LEFT_PAGE);
}

BOOST_AUTO_TEST_CASE(image_view_is_direction_independent) {
  for (const Qt::LayoutDirection direction : {Qt::LeftToRight, Qt::RightToLeft}) {
    const auto pages = makePages(direction);
    const PageSequence seq = pages->toPageSequence(IMAGE_VIEW);
    BOOST_REQUIRE_EQUAL(seq.numPages(), 2u);
    BOOST_CHECK(seq.pageAt(0).id().subPage() == PageId::SINGLE_PAGE);
    BOOST_CHECK(seq.pageAt(1).id().subPage() == PageId::SINGLE_PAGE);
    BOOST_CHECK_EQUAL(seq.pageAt(1).id().imageId().filePath().toStdString(), kSpreadPath);
  }
}

BOOST_AUTO_TEST_CASE(output_names_follow_reading_direction) {
  const ImageId spread(kSpreadPath, 0);
  const PageId left(spread, PageId::LEFT_PAGE);
  const PageId right(spread, PageId::RIGHT_PAGE);

  const OutputFileNameGenerator ltr(std::make_shared<FileNameDisambiguator>(), "/out", Qt::LeftToRight);
  BOOST_CHECK_EQUAL(ltr.fileNameFor(left).toStdString(), "spread_1L.tif");
  BOOST_CHECK_EQUAL(ltr.fileNameFor(right).toStdString(), "spread_2R.tif");

  const OutputFileNameGenerator rtl(std::make_shared<FileNameDisambiguator>(), "/out", Qt::RightToLeft);
  BOOST_CHECK(rtl.layoutDirection() == Qt::RightToLeft);
  BOOST_CHECK_EQUAL(rtl.fileNameFor(right).toStdString(), "spread_1R.tif");
  BOOST_CHECK_EQUAL(rtl.fileNameFor(left).toStdString(), "spread_2L.tif");
}

BOOST_AUTO_TEST_CASE(output_names_for_multipage_pdf_follow_reading_direction) {
  // PDF imports are a single multi-page ImageId; page index is 1-based.
  const ImageId pdfPage("/scans/book.pdf", 3);
  const PageId left(pdfPage, PageId::LEFT_PAGE);
  const PageId right(pdfPage, PageId::RIGHT_PAGE);

  const OutputFileNameGenerator rtl(std::make_shared<FileNameDisambiguator>(), "/out", Qt::RightToLeft);
  BOOST_CHECK_EQUAL(rtl.fileNameFor(right).toStdString(), "book_page0003_1R.tif");
  BOOST_CHECK_EQUAL(rtl.fileNameFor(left).toStdString(), "book_page0003_2L.tif");

  const OutputFileNameGenerator ltr(std::make_shared<FileNameDisambiguator>(), "/out", Qt::LeftToRight);
  BOOST_CHECK_EQUAL(ltr.fileNameFor(left).toStdString(), "book_page0003_1L.tif");
  BOOST_CHECK_EQUAL(ltr.fileNameFor(right).toStdString(), "book_page0003_2R.tif");
}

BOOST_AUTO_TEST_CASE(default_generator_is_ltr) {
  const OutputFileNameGenerator gen;
  BOOST_CHECK(gen.layoutDirection() == Qt::LeftToRight);
}

BOOST_AUTO_TEST_SUITE_END()
}  // namespace Tests
