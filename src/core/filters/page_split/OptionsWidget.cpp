// Copyright (C) 2019  Joseph Artsimovich <joseph.artsimovich@gmail.com>, 4lex4 <4lex49@zoho.com>
// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#include "OptionsWidget.h"

#include <core/IconProvider.h>

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <cassert>
#include <utility>

#include "ApplyLayoutType.h"
#include "Filter.h"
#include "ProjectPages.h"
#include "ScopedIncDec.h"
#include "Settings.h"
#include "SplitModeDialog.h"

namespace page_split {
OptionsWidget::OptionsWidget(std::shared_ptr<Settings> settings,
                             std::shared_ptr<ProjectPages> pageSequence,
                             const PageSelectionAccessor& pageSelectionAccessor)
    : m_settings(std::move(settings)),
      m_pages(std::move(pageSequence)),
      m_pageSelectionAccessor(pageSelectionAccessor),
      m_pageOrderCB(nullptr),
      m_connectionManager(std::bind(&OptionsWidget::setupUiConnections, this)) {
  setupUi(this);
  setupIcons();

  {
    auto* row = new QHBoxLayout();
    auto* label = new QLabel(tr("First page:"), this);
    m_pageOrderCB = new QComboBox(this);
    m_pageOrderCB->addItem(tr("Left page (left to right)"), static_cast<int>(Qt::LeftToRight));
    m_pageOrderCB->addItem(tr("Right page (right to left)"), static_cast<int>(Qt::RightToLeft));
    m_pageOrderCB->setToolTip(
        tr("Which half of a split image comes first in the page order and the exported PDF.\n"
           "Choose the right page for books bound on the right, such as Japanese vertical text.\n"
           "Applies to the whole project."));
    label->setBuddy(m_pageOrderCB);
    row->addWidget(label);
    row->addWidget(m_pageOrderCB, 1);
    verticalLayout->addLayout(row);
  }

  // Workaround for QTBUG-182
  auto* grp = new QButtonGroup(this);
  grp->addButton(autoBtn);
  grp->addButton(manualBtn);

  setupUiConnections();
}

OptionsWidget::~OptionsWidget() = default;

void OptionsWidget::preUpdateUI(const PageId& pageId) {
  auto block = m_connectionManager.getScopedBlock();

  m_pageId = pageId;
  m_pageOrderCB->setCurrentIndex(m_pageOrderCB->findData(static_cast<int>(m_pages->layoutDirection())));
  const Settings::Record record(m_settings->getPageRecord(pageId.imageId()));
  const LayoutType layoutType(record.combinedLayoutType());

  switch (layoutType) {
    case AUTO_LAYOUT_TYPE:
      // Uncheck all buttons.  Can only be done
      // by playing with exclusiveness.
      twoPagesBtn->setChecked(true);
      twoPagesBtn->setAutoExclusive(false);
      twoPagesBtn->setChecked(false);
      twoPagesBtn->setAutoExclusive(true);
      break;
    case SINGLE_PAGE_UNCUT:
      singlePageUncutBtn->setChecked(true);
      break;
    case PAGE_PLUS_OFFCUT:
      pagePlusOffcutBtn->setChecked(true);
      break;
    case TWO_PAGES:
      twoPagesBtn->setChecked(true);
      break;
  }

  splitLineGroup->setVisible(layoutType != SINGLE_PAGE_UNCUT);

  if (layoutType == AUTO_LAYOUT_TYPE) {
    changeBtn->setEnabled(false);
    scopeLabel->setText("?");
  } else {
    changeBtn->setEnabled(true);
    scopeLabel->setText(tr("Set manually"));
  }

  // Uncheck both the Auto and Manual buttons.
  autoBtn->setChecked(true);
  autoBtn->setAutoExclusive(false);
  autoBtn->setChecked(false);
  autoBtn->setAutoExclusive(true);
  // And disable both of them.
  autoBtn->setEnabled(false);
  manualBtn->setEnabled(false);
}  // OptionsWidget::preUpdateUI

void OptionsWidget::postUpdateUI(const UiData& uiData) {
  auto block = m_connectionManager.getScopedBlock();

  m_uiData = uiData;

  changeBtn->setEnabled(true);
  autoBtn->setEnabled(true);
  manualBtn->setEnabled(true);

  if (uiData.splitLineMode() == MODE_AUTO) {
    autoBtn->setChecked(true);
  } else {
    manualBtn->setChecked(true);
  }

  const PageLayout::Type layoutType = uiData.pageLayout().type();

  switch (layoutType) {
    case PageLayout::SINGLE_PAGE_UNCUT:
      singlePageUncutBtn->setChecked(true);
      break;
    case PageLayout::SINGLE_PAGE_CUT:
      pagePlusOffcutBtn->setChecked(true);
      break;
    case PageLayout::TWO_PAGES:
      twoPagesBtn->setChecked(true);
      break;
  }

  splitLineGroup->setVisible(layoutType != PageLayout::SINGLE_PAGE_UNCUT);

  if (uiData.layoutTypeAutoDetected()) {
    scopeLabel->setText(tr("Auto detected"));
  }
}  // OptionsWidget::postUpdateUI

void OptionsWidget::pageLayoutSetExternally(const PageLayout& pageLayout) {
  auto block = m_connectionManager.getScopedBlock();

  m_uiData.setPageLayout(pageLayout);
  m_uiData.setSplitLineMode(MODE_MANUAL);
  commitCurrentParams();

  manualBtn->setChecked(true);

  emit invalidateThumbnail(m_pageId);
}

void OptionsWidget::layoutTypeButtonToggled(const bool checked) {
  if (!checked) {
    return;
  }

  LayoutType lt;
  ProjectPages::LayoutType plt = ProjectPages::ONE_PAGE_LAYOUT;

  QObject* button = sender();
  if (button == singlePageUncutBtn) {
    lt = SINGLE_PAGE_UNCUT;
  } else if (button == pagePlusOffcutBtn) {
    lt = PAGE_PLUS_OFFCUT;
  } else {
    assert(button == twoPagesBtn);
    lt = TWO_PAGES;
    plt = ProjectPages::TWO_PAGE_LAYOUT;
  }

  splitLineGroup->setVisible(lt != SINGLE_PAGE_UNCUT);
  scopeLabel->setText(tr("Set manually"));

  // Apply to all selected pages if multiple are selected
  applyLayoutTypeToSelectedPages(lt);
}  // OptionsWidget::layoutTypeButtonToggled

void OptionsWidget::showChangeDialog() {
  const Settings::Record record(m_settings->getPageRecord(m_pageId.imageId()));
  const Params* params = record.params();
  const PageLayout::Type autoDetectedLayoutType
      = params ? params->pageLayout().type() : m_uiData.pageLayout().type();
  const AutoManualMode splitLineMode = params ? params->splitLineMode() : m_uiData.splitLineMode();

  auto* dialog = new SplitModeDialog(this, m_pageId, m_pageSelectionAccessor, record.combinedLayoutType(),
                                     autoDetectedLayoutType, splitLineMode);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  connect(dialog, SIGNAL(accepted(const std::set<PageId>&, LayoutType)), this,
          SLOT(layoutTypeSet(const std::set<PageId>&, LayoutType)));
  dialog->show();
}

void OptionsWidget::layoutTypeSet(const std::set<PageId>& pages, const LayoutType layoutType) {
  if (pages.empty()) {
    return;
  }

  if ((layoutType != AUTO_LAYOUT_TYPE) && (layoutType != SINGLE_PAGE_UNCUT)) {
    const Params sourceParams = *(m_settings->getPageRecord(m_pageId.imageId()).params());
    applyManualSplitToScope(*m_settings, pages, sourceParams, layoutType);
  } else {
    for (const PageId& pageId : pages) {
      Settings::UpdateAction updateAction;
      updateAction.setLayoutType(layoutType);
      m_settings->updatePage(pageId.imageId(), updateAction);
    }
  }

  if (pages.size() > 1) {
    emit invalidateAllThumbnails();
  } else {
    for (const PageId& pageId : pages) {
      emit invalidateThumbnail(pageId);
    }
  }

  if (layoutType == AUTO_LAYOUT_TYPE) {
    scopeLabel->setText(tr("Auto detected"));
    emit reloadRequested();
  } else {
    scopeLabel->setText(tr("Set manually"));
  }
}  // OptionsWidget::layoutTypeSet

void OptionsWidget::splitLineModeChanged(const bool autoMode) {
  if (autoMode) {
    Settings::UpdateAction update;
    update.clearParams();
    m_settings->updatePage(m_pageId.imageId(), update);
    m_uiData.setSplitLineMode(MODE_AUTO);
    emit reloadRequested();
  } else {
    m_uiData.setSplitLineMode(MODE_MANUAL);
    commitCurrentParams();
  }
}


void OptionsWidget::commitCurrentParams() {
  const Params params(m_uiData.pageLayout(), m_uiData.dependencies(), m_uiData.splitLineMode());
  Settings::UpdateAction update;
  update.setParams(params);
  m_settings->updatePage(m_pageId.imageId(), update);
}

#define CONNECT(...) m_connectionManager.addConnection(connect(__VA_ARGS__))

void OptionsWidget::setupUiConnections() {
  CONNECT(singlePageUncutBtn, SIGNAL(toggled(bool)), this, SLOT(layoutTypeButtonToggled(bool)));
  CONNECT(pagePlusOffcutBtn, SIGNAL(toggled(bool)), this, SLOT(layoutTypeButtonToggled(bool)));
  CONNECT(twoPagesBtn, SIGNAL(toggled(bool)), this, SLOT(layoutTypeButtonToggled(bool)));
  CONNECT(changeBtn, SIGNAL(clicked()), this, SLOT(showChangeDialog()));
  CONNECT(autoBtn, SIGNAL(toggled(bool)), this, SLOT(splitLineModeChanged(bool)));
  CONNECT(resetAllSplitsBtn, SIGNAL(clicked()), this, SLOT(resetAllSplits()));
  CONNECT(m_pageOrderCB, SIGNAL(currentIndexChanged(int)), this, SLOT(pageOrderSelected(int)));
}

#undef CONNECT

void OptionsWidget::resetAllSplits() {
  // Clear all page split settings and reset to single-page layout
  m_settings->clear();
  m_settings->setLayoutTypeForAllPages(SINGLE_PAGE_UNCUT);

  emit invalidateAllThumbnails();
  emit reloadRequested();
}

void OptionsWidget::pageOrderSelected(const int index) {
  const auto direction = static_cast<Qt::LayoutDirection>(m_pageOrderCB->itemData(index).toInt());
  if (direction == m_pages->layoutDirection()) {
    return;
  }
  m_pages->setLayoutDirection(direction);
  emit pageOrderChanged();
}

void OptionsWidget::setupIcons() {
  auto& iconProvider = IconProvider::getInstance();
  singlePageUncutBtn->setIcon(iconProvider.getIcon("single_page_uncut"));
  pagePlusOffcutBtn->setIcon(iconProvider.getIcon("right_page_plus_offcut"));
  twoPagesBtn->setIcon(iconProvider.getIcon("two_pages"));
}

void OptionsWidget::applyLayoutTypeToSelectedPages(LayoutType lt) {
  const std::set<PageId> selectedPages = m_pageSelectionAccessor.selectedPages();

  // Determine pages to update
  std::set<PageId> pagesToUpdate;
  if (selectedPages.size() > 1 && selectedPages.find(m_pageId) != selectedPages.end()) {
    pagesToUpdate = selectedPages;
  } else {
    pagesToUpdate.insert(m_pageId);
  }

  ProjectPages::LayoutType plt = (lt == TWO_PAGES) ? ProjectPages::TWO_PAGE_LAYOUT : ProjectPages::ONE_PAGE_LAYOUT;

  for (const PageId& pageId : pagesToUpdate) {
    Settings::UpdateAction update;
    update.setLayoutType(lt);

    m_pages->setLayoutTypeFor(pageId.imageId(), plt);

    if ((lt == PAGE_PLUS_OFFCUT) || ((lt != SINGLE_PAGE_UNCUT) && (m_uiData.splitLineMode() == MODE_AUTO))) {
      m_settings->updatePage(pageId.imageId(), update);
    } else {
      PageLayout::Type pageLayoutType;
      if (lt == SINGLE_PAGE_UNCUT) {
        pageLayoutType = PageLayout::SINGLE_PAGE_UNCUT;
      } else {
        pageLayoutType = PageLayout::TWO_PAGES;
      }

      PageLayout newLayout(m_uiData.pageLayout());
      newLayout.setType(pageLayoutType);
      const Params newParams(newLayout, m_uiData.dependencies(), m_uiData.splitLineMode());

      update.setParams(newParams);
      m_settings->updatePage(pageId.imageId(), update);

      if (pageId == m_pageId) {
        m_uiData.setPageLayout(newLayout);
        emit pageLayoutSetLocally(newLayout);
      }
    }
  }

  if (pagesToUpdate.size() > 1) {
    emit invalidateAllThumbnails();
    // Also explicitly invalidate current page to ensure it gets proper thumbnail treatment
    emit invalidateThumbnail(m_pageId);
    emit reloadRequested();
  } else {
    if ((lt == PAGE_PLUS_OFFCUT) || ((lt != SINGLE_PAGE_UNCUT) && (m_uiData.splitLineMode() == MODE_AUTO))) {
      emit reloadRequested();
    } else {
      emit invalidateThumbnail(m_pageId);
    }
  }
}

/*============================= Widget::UiData ==========================*/

OptionsWidget::UiData::UiData() : m_splitLineMode(MODE_AUTO), m_layoutTypeAutoDetected(false) {}

OptionsWidget::UiData::~UiData() = default;
}  // namespace page_split
