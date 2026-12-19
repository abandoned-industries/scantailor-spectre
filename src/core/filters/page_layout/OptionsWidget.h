// Copyright (C) 2019  Joseph Artsimovich <joseph.artsimovich@gmail.com>, 4lex4 <4lex49@zoho.com>
// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#ifndef SCANTAILOR_PAGE_LAYOUT_OPTIONSWIDGET_H_
#define SCANTAILOR_PAGE_LAYOUT_OPTIONSWIDGET_H_

#include <UnitsListener.h>
#include <core/ConnectionManager.h>

#include <QIcon>
#include <list>
#include <memory>
#include <set>
#include <unordered_map>

#include "Alignment.h"
#include "PaperFit.h"
#include "FilterOptionsWidget.h"
#include "Margins.h"
#include "PageId.h"
#include "PageSelectionAccessor.h"
#include "ui_OptionsWidget.h"

class QCheckBox;
class QPushButton;
class QToolButton;
class ProjectPages;

namespace page_layout {
class PaperFitWidget;

class Settings;

class OptionsWidget : public FilterOptionsWidget, public UnitsListener, private Ui::OptionsWidget {
  Q_OBJECT
 public:
  OptionsWidget(std::shared_ptr<Settings> settings, const PageSelectionAccessor& pageSelectionAccessor);

  ~OptionsWidget() override;

  void preUpdateUI(const PageInfo& pageInfo, const Margins& marginsMm, const Alignment& alignment);

  void postUpdateUI();

  bool leftRightLinked() const;

  bool topBottomLinked() const;

  const Margins& marginsMM() const;

  const Alignment& alignment() const;

  void onUnitsChanged(Units units) override;

 signals:

  void leftRightLinkToggled(bool linked);

  void topBottomLinkToggled(bool linked);

  void alignmentChanged(const Alignment& alignment);

  void marginsSetLocally(const Margins& marginsMm);

  void aggregateHardSizeChanged();

 public slots:

  void marginsSetExternally(const Margins& marginsMm);

  /** Live update from a fit-to-paper margins drag in the image view. */
  void paperFitMarginsSetExternally(const Margins& paperMarginsMm);

  /** A fit-to-paper margins drag finished in the image view. */
  void paperFitSetExternally(const PaperFit& paperFit);

 private slots:

  void horMarginsChanged(double val);

  void vertMarginsChanged(double val);

  void autoMarginsToggled(bool checked);

  void horizontalAlignmentModeChanged(int idx);

  void verticalAlignmentModeChanged(int idx);

  void topBottomLinkClicked();

  void leftRightLinkClicked();

  void alignWithOthersToggled();

  void alignmentButtonClicked();

  void fullBleedToggled(bool checked);

  void paperFitChanged();

  void showApplyPageLayoutDialog();

  void applyPageLayout(const std::set<PageId>& pages);

  void applyMargins(const std::set<PageId>& pages);

  void applyAlignment(const std::set<PageId>& pages);

  void showApplyPaperFitDialog();

  void applyPaperFit(const std::set<PageId>& pages);

 private:
  using AlignmentByButton = std::unordered_map<QToolButton*, Alignment>;

  void updateMarginsDisplay();

  void updateLinkDisplay(QToolButton* button, bool linked);

  void updateAlignmentButtonsEnabled();

  void updateMarginsControlsEnabled();

  void updateAutoModeButtons();

  void updateAlignmentModeEnabled();

  void updateFullBleedControls();

  QToolButton* getCheckedAlignmentButton() const;

  void setupUiConnections();

  void setupIcons();

  void applyMarginsToSelectedPages();

  void applyAlignmentToSelectedPages();

  void applyFullBleedToSelectedPages();

  void updatePaperFitScaleInfo();

  std::shared_ptr<Settings> m_settings;
  PageSelectionAccessor m_pageSelectionAccessor;
  QIcon m_chainIcon;
  QIcon m_brokenChainIcon;
  AlignmentByButton m_alignmentByButton;
  PageId m_pageId;
  Dpi m_dpi;
  Margins m_marginsMM;
  Alignment m_alignment;
  bool m_leftRightLinked;
  bool m_topBottomLinked;
  bool m_fullBleed;
  QCheckBox* m_fullBleedCB;
  PaperFit m_paperFit;
  PaperFitWidget* m_paperFitWidget;
  QPushButton* m_applyPaperFitBtn;
  QButtonGroup* m_alignmentButtonGroup;

  ConnectionManager m_connectionManager;
};
}  // namespace page_layout
#endif  // ifndef SCANTAILOR_PAGE_LAYOUT_OPTIONSWIDGET_H_
