#include <BinaryThreshold.h>
#include <FilterData.h>
#include <ImageId.h>
#include <ImageSettings.h>
#include <NullTaskStatus.h>
#include <PageId.h>

#include <QImage>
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
#include "filters/page_layout/PaperFit.h"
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
  double postScaleFactor = 1.0;
  const QPolygonF pageRectPhys(page_layout::Utils::calcPageRectPhys(
      data.xform(), contentRectPhys, *layoutParams,
      layoutSettings.getAggregateHardSizeMM(), &postScaleFactor));

  ImageTransformation outputXform(data.xform());
  outputXform.setPostCropArea(page_layout::Utils::shiftToRoundedOrigin(
      outputXform.transform().map(pageRectPhys)));
  outputXform.setPostScaleFactor(postScaleFactor);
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

BOOST_AUTO_TEST_CASE(fit_to_paper_renders_exact_a4_page_with_scaled_content) {
  const FilterData data(makeData(QSize(1000, 1400)));
  const PageId pageId(ImageId(QStringLiteral("paper-fit"), 1));
  const QRectF page(data.xform().resultingRect());
  // 200 x 300 px at 300 dpi = 16.93 x 25.4 mm.
  const QRectF content(300, 400, 200, 300);

  page_layout::PaperFit paperFit;
  paperFit.setEnabled(true);
  paperFit.setPaper(page_layout::PaperFit::A4);
  paperFit.setMarginsMM(Margins(10.0, 10.0, 10.0, 10.0));
  paperFit.setMaxScale(20.0);

  page_layout::Settings layoutSettings;
  layoutSettings.setPageParams(
      pageId, page_layout::Params(Margins(5, 5, 5, 5), page, content,
                                  page_layout::Utils::calcRectSizeMM(data.xform(), content),
                                  page_layout::Alignment(page_layout::Alignment::TOP, page_layout::Alignment::HCENTER),
                                  false, false, paperFit));

  const RenderedPage rendered(renderPage(data, pageId, content, layoutSettings));

  // A4 at 300 dpi is 2480 x 3508 px, and the image is still tagged 300 dpi,
  // so a PDF built from it gets an A4 page.
  BOOST_CHECK_SMALL(rendered.image.width() - 2480, 3);
  BOOST_CHECK_SMALL(rendered.image.height() - 3508, 3);
  BOOST_CHECK_SMALL(rendered.image.dotsPerMeterX() - 11811, 2);

  // Height limits the scale: content fills 297 - 20 = 277 mm = 3272 px,
  // starting at the 10 mm (118 px) top margin, centred horizontally.
  BOOST_CHECK_SMALL(rendered.contentRect.height() - 3272, 4);
  BOOST_CHECK_SMALL(rendered.contentRect.top() - 118, 7);
  const int leftGap = rendered.contentRect.left();
  const int rightGap = rendered.image.width() - (rendered.contentRect.left() + rendered.contentRect.width());
  // The page origin is rounded to whole source pixels before scaling, so the
  // content may sit up to half a source pixel (~5.5 px at this scale) off.
  BOOST_CHECK_SMALL(leftGap - rightGap, 12);
}

BOOST_AUTO_TEST_CASE(paper_fit_scale_honours_limits_and_orientation) {
  page_layout::PaperFit paperFit;
  paperFit.setPaper(page_layout::PaperFit::A4);
  paperFit.setMarginsMM(Margins(0, 0, 0, 0));

  // Width-limited portrait: 105 mm wide content doubles to 210 mm.
  BOOST_CHECK_CLOSE(paperFit.calcScale(QSizeF(105, 120)), 2.0, 1e-6);

  // Wide content picks landscape under AUTO.
  BOOST_CHECK(paperFit.resolvedPaperSizeMM(QSizeF(200, 100)) == QSizeF(297, 210));
  paperFit.setOrientation(page_layout::PaperFit::PORTRAIT);
  BOOST_CHECK(paperFit.resolvedPaperSizeMM(QSizeF(200, 100)) == QSizeF(210, 297));

  // Enlargement is capped.
  paperFit.setMaxScale(3.0);
  BOOST_CHECK_CLOSE(paperFit.calcScale(QSizeF(10, 10)), 3.0, 1e-6);

  // Oversized content shrinks only when allowed.
  BOOST_CHECK_CLOSE(paperFit.calcScale(QSizeF(420, 297)), 0.5, 1e-6);
  paperFit.setShrinkAllowed(false);
  BOOST_CHECK_CLOSE(paperFit.calcScale(QSizeF(420, 297)), 1.0, 1e-6);
}

BOOST_AUTO_TEST_CASE(paper_fit_survives_project_xml_and_defaults_off_for_old_projects) {
  page_layout::PaperFit paperFit;
  paperFit.setEnabled(true);
  paperFit.setPaper(page_layout::PaperFit::CUSTOM);
  paperFit.setCustomSizeMM(QSizeF(150, 220));
  paperFit.setOrientation(page_layout::PaperFit::LANDSCAPE);
  paperFit.setMarginsMM(Margins(1, 2, 3, 4));
  paperFit.setShrinkAllowed(false);
  paperFit.setMaxScale(2.5);
  const page_layout::Params params(Margins(), QRectF(0, 0, 10, 10), QRectF(1, 1, 5, 5), QSizeF(5, 5),
                                   page_layout::Alignment(), false, false, paperFit);

  QDomDocument doc;
  const QDomElement el(params.toXml(doc, QStringLiteral("params")));
  const page_layout::Params roundTrip(el);
  BOOST_CHECK(roundTrip.paperFit() == paperFit);
  BOOST_CHECK(roundTrip.isPaperFitActive());

  QDomElement legacyEl(el.cloneNode(true).toElement());
  legacyEl.removeChild(legacyEl.namedItem(QStringLiteral("paperFit")));
  const page_layout::Params legacy(legacyEl);
  BOOST_CHECK(!legacy.paperFit().isEnabled());
  BOOST_CHECK(!legacy.isPaperFitActive());
}

BOOST_AUTO_TEST_CASE(output_cache_invalidated_by_paper_fit_scale) {
  const QSize imageSize(1000, 1400);
  ImageTransformation xform(QRectF(QPointF(0, 0), imageSize), Dpi(300, 300));
  ImageTransformation scaledXform(xform);
  scaledXform.setPostScaleFactor(1.5);
  auto makeParams = [&](const ImageTransformation& x) {
    return output::OutputImageParams(
        imageSize, QRect(QPoint(0, 0), imageSize), x, Dpi(300, 300), output::ColorParams(),
        output::SplittingOptions(), output::DewarpingOptions(), dewarping::DistortionModel(),
        output::DepthPerception(), 0.0, output::PictureShapeOptions(), output::OutputProcessingParams(), true);
  };
  const output::OutputImageParams plain(makeParams(xform));
  const output::OutputImageParams scaled(makeParams(scaledXform));
  BOOST_CHECK(!plain.matches(scaled));

  QDomDocument doc;
  const output::OutputImageParams roundTrip(scaled.toXml(doc, QStringLiteral("p")));
  BOOST_CHECK(scaled.matches(roundTrip));
}

BOOST_AUTO_TEST_SUITE_END()
