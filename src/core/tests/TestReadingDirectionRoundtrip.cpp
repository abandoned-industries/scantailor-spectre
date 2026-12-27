// Copyright (C) 2026 ScanTailor Spectre contributors
// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

// Reading direction persistence: ProjectWriter stores layoutDirection="RTL"/"LTR"
// on the project root and ProjectReader rebuilds ProjectPages with the same
// direction, so a saved-and-reopened RTL project still orders the right
// sub-page of every spread before the left one. A project file without the
// attribute reads as left-to-right.

#include <ProjectReader.h>
#include <ProjectWriter.h>
#include <StageSequence.h>

#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QTemporaryDir>
#include <boost/test/unit_test.hpp>
#include <memory>
#include <vector>

#include "Dpi.h"
#include "FileNameDisambiguator.h"
#include "ImageId.h"
#include "ImageInfo.h"
#include "ImageMetadata.h"
#include "OutputFileNameGenerator.h"
#include "PageId.h"
#include "PageInfo.h"
#include "PageSequence.h"
#include "ProjectPages.h"
#include "RoundtripProjectBuilder.h"
#include "SelectedPage.h"

namespace Tests {
namespace {

std::shared_ptr<ProjectPages> makeSpreadPages(const QString& scansDir, const Qt::LayoutDirection direction) {
  const ImageMetadata meta(QSize(2000, 1400), Dpi(300, 300));
  const std::vector<ImageInfo> images{
      ImageInfo(ImageId(scansDir + "/spread.png", 0), meta, 2, false, false),
  };
  return std::make_shared<ProjectPages>(images, direction);
}

QString writeProject(const std::shared_ptr<ProjectPages>& pages, const QString& projectFile, const QString& outDir) {
  StageSequence stages(pages, makeNullAccessor());
  const OutputFileNameGenerator gen(std::make_shared<FileNameDisambiguator>(), outDir, pages->layoutDirection());
  const ProjectWriter writer(pages, SelectedPage(), gen);
  BOOST_REQUIRE(writer.write(projectFile, stages.filters()));
  QFile file(projectFile);
  BOOST_REQUIRE(file.open(QIODevice::ReadOnly));
  return QString::fromUtf8(file.readAll());
}

QDomDocument parse(const QString& xml) {
  QDomDocument doc;
  BOOST_REQUIRE(doc.setContent(xml));
  return doc;
}

struct Env {
  QTemporaryDir temp;
  QString scansDir;
  QString outDir;
  Env() {
    BOOST_REQUIRE(temp.isValid());
    const QDir dir(temp.path());
    BOOST_REQUIRE(dir.mkpath("scans"));
    BOOST_REQUIRE(dir.mkpath("out"));
    scansDir = dir.filePath("scans");
    outDir = dir.filePath("out");
  }
  QString projectFile() const { return QDir(temp.path()).filePath("project.ScanTailor"); }
};

}  // namespace

BOOST_AUTO_TEST_SUITE(ReadingDirectionRoundtripTestSuite)

BOOST_AUTO_TEST_CASE(rtl_direction_survives_save_and_reopen) {
  Env env;
  const auto pages = makeSpreadPages(env.scansDir, Qt::RightToLeft);
  const QString xml = writeProject(pages, env.projectFile(), env.outDir);

  QDomDocument doc = parse(xml);
  BOOST_CHECK_EQUAL(doc.documentElement().attribute("layoutDirection").toStdString(), "RTL");

  const ProjectReader reader(doc, env.projectFile());
  BOOST_REQUIRE(reader.success());
  BOOST_CHECK(reader.pages()->layoutDirection() == Qt::RightToLeft);
  BOOST_CHECK(reader.namingDisambiguator() != nullptr);

  const PageSequence seq = reader.pages()->toPageSequence(PAGE_VIEW);
  BOOST_REQUIRE_EQUAL(seq.numPages(), 2u);
  BOOST_CHECK(seq.pageAt(0).id().subPage() == PageId::RIGHT_PAGE);
  BOOST_CHECK(seq.pageAt(1).id().subPage() == PageId::LEFT_PAGE);

  // Output numbering rebuilt from the reopened project follows RTL too.
  const OutputFileNameGenerator gen(reader.namingDisambiguator(), reader.outputDirectory(),
                                    reader.pages()->layoutDirection());
  BOOST_CHECK_EQUAL(gen.fileNameFor(seq.pageAt(0).id()).toStdString(), "spread_1R.tif");
  BOOST_CHECK_EQUAL(gen.fileNameFor(seq.pageAt(1).id()).toStdString(), "spread_2L.tif");

  // Second save keeps the attribute (no drift across save/reopen/save).
  const QString xml2 = writeProject(reader.pages(), env.projectFile(), env.outDir);
  BOOST_CHECK_EQUAL(parse(xml2).documentElement().attribute("layoutDirection").toStdString(), "RTL");
}

BOOST_AUTO_TEST_CASE(ltr_direction_survives_save_and_reopen) {
  Env env;
  const auto pages = makeSpreadPages(env.scansDir, Qt::LeftToRight);
  const QString xml = writeProject(pages, env.projectFile(), env.outDir);

  QDomDocument doc = parse(xml);
  BOOST_CHECK_EQUAL(doc.documentElement().attribute("layoutDirection").toStdString(), "LTR");

  const ProjectReader reader(doc, env.projectFile());
  BOOST_REQUIRE(reader.success());
  BOOST_CHECK(reader.pages()->layoutDirection() == Qt::LeftToRight);

  const PageSequence seq = reader.pages()->toPageSequence(PAGE_VIEW);
  BOOST_REQUIRE_EQUAL(seq.numPages(), 2u);
  BOOST_CHECK(seq.pageAt(0).id().subPage() == PageId::LEFT_PAGE);
  BOOST_CHECK(seq.pageAt(1).id().subPage() == PageId::RIGHT_PAGE);
}

BOOST_AUTO_TEST_CASE(missing_direction_attribute_reads_as_ltr) {
  Env env;
  const auto pages = makeSpreadPages(env.scansDir, Qt::RightToLeft);
  const QString xml = writeProject(pages, env.projectFile(), env.outDir);

  QDomDocument doc = parse(xml);
  doc.documentElement().removeAttribute("layoutDirection");
  const ProjectReader reader(doc, env.projectFile());
  BOOST_REQUIRE(reader.success());
  BOOST_CHECK(reader.pages()->layoutDirection() == Qt::LeftToRight);
}

BOOST_AUTO_TEST_SUITE_END()
}  // namespace Tests
