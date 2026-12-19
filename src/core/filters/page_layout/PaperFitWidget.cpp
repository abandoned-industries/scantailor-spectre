// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#include "PaperFitWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>

namespace page_layout {
namespace {
QDoubleSpinBox* makeMmSpinBox(QWidget* parent, double min, double max) {
  auto* sb = new QDoubleSpinBox(parent);
  sb->setRange(min, max);
  sb->setDecimals(1);
  sb->setSingleStep(1.0);
  sb->setSuffix(" mm");
  sb->setKeyboardTracking(false);
  return sb;
}
}  // namespace

PaperFitWidget::PaperFitWidget(QWidget* parent) : QGroupBox(parent), m_updating(false) {
  setTitle(tr("Fit content to paper"));
  setCheckable(true);
  setChecked(false);
  setToolTip(tr("Scale the selected content so that it fills the paper inside the paper margins.\n"
                "The output page gets exactly the paper size."));

  auto* form = new QFormLayout(this);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

  m_paperCB = new QComboBox(this);
  for (PaperFit::Paper paper : {PaperFit::A3, PaperFit::A4, PaperFit::A5, PaperFit::B4, PaperFit::B5, PaperFit::B6,
                                PaperFit::LETTER, PaperFit::LEGAL}) {
    const QSizeF size(PaperFit::paperSizeMM(paper));
    m_paperCB->addItem(QString("%1 (%2 × %3 mm)")
                           .arg(PaperFit::paperDisplayName(paper))
                           .arg(size.width(), 0, 'g', 4)
                           .arg(size.height(), 0, 'g', 4),
                       static_cast<int>(paper));
  }
  m_paperCB->addItem(tr("Custom"), static_cast<int>(PaperFit::CUSTOM));
  form->addRow(tr("Paper:"), m_paperCB);

  auto* customRow = new QHBoxLayout();
  m_customWidthSB = makeMmSpinBox(this, 10.0, 2000.0);
  m_customHeightSB = makeMmSpinBox(this, 10.0, 2000.0);
  customRow->addWidget(m_customWidthSB);
  customRow->addWidget(new QLabel("×", this));
  customRow->addWidget(m_customHeightSB);
  form->addRow(tr("Size:"), customRow);

  m_orientationCB = new QComboBox(this);
  m_orientationCB->addItem(tr("Auto"), static_cast<int>(PaperFit::AUTO));
  m_orientationCB->addItem(tr("Portrait"), static_cast<int>(PaperFit::PORTRAIT));
  m_orientationCB->addItem(tr("Landscape"), static_cast<int>(PaperFit::LANDSCAPE));
  m_orientationCB->setToolTip(tr("Auto uses landscape for content wider than it is tall."));
  form->addRow(tr("Orientation:"), m_orientationCB);

  auto* marginsGrid = new QGridLayout();
  m_topSB = makeMmSpinBox(this, 0.0, 500.0);
  m_bottomSB = makeMmSpinBox(this, 0.0, 500.0);
  m_leftSB = makeMmSpinBox(this, 0.0, 500.0);
  m_rightSB = makeMmSpinBox(this, 0.0, 500.0);
  marginsGrid->addWidget(new QLabel(tr("Top"), this), 0, 0);
  marginsGrid->addWidget(m_topSB, 0, 1);
  marginsGrid->addWidget(new QLabel(tr("Bottom"), this), 0, 2);
  marginsGrid->addWidget(m_bottomSB, 0, 3);
  marginsGrid->addWidget(new QLabel(tr("Left"), this), 1, 0);
  marginsGrid->addWidget(m_leftSB, 1, 1);
  marginsGrid->addWidget(new QLabel(tr("Right"), this), 1, 2);
  marginsGrid->addWidget(m_rightSB, 1, 3);
  form->addRow(tr("Paper margins:"), marginsGrid);

  m_allowShrinkCB = new QCheckBox(tr("Shrink content larger than the paper"), this);
  form->addRow(m_allowShrinkCB);

  m_maxScaleSB = new QDoubleSpinBox(this);
  m_maxScaleSB->setRange(1.0, 20.0);
  m_maxScaleSB->setDecimals(2);
  m_maxScaleSB->setSingleStep(0.25);
  m_maxScaleSB->setSuffix(" ×");
  m_maxScaleSB->setKeyboardTracking(false);
  m_maxScaleSB->setToolTip(tr("Upper bound on enlargement."));
  form->addRow(tr("Max enlargement:"), m_maxScaleSB);

  m_scaleLabel = new QLabel(this);
  m_scaleLabel->setStyleSheet("QLabel { color: #666; }");
  m_scaleLabel->hide();
  form->addRow(m_scaleLabel);

  setPaperFit(PaperFit());

  connect(this, &QGroupBox::toggled, this, &PaperFitWidget::onChanged);
  connect(m_paperCB, qOverload<int>(&QComboBox::currentIndexChanged), this, &PaperFitWidget::onChanged);
  connect(m_orientationCB, qOverload<int>(&QComboBox::currentIndexChanged), this, &PaperFitWidget::onChanged);
  for (QDoubleSpinBox* sb :
       {m_customWidthSB, m_customHeightSB, m_topSB, m_bottomSB, m_leftSB, m_rightSB, m_maxScaleSB}) {
    connect(sb, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &PaperFitWidget::onChanged);
  }
  connect(m_allowShrinkCB, &QCheckBox::toggled, this, &PaperFitWidget::onChanged);
}

void PaperFitWidget::setPaperFit(const PaperFit& paperFit) {
  m_updating = true;
  setChecked(paperFit.isEnabled());
  const int paperIdx = m_paperCB->findData(static_cast<int>(paperFit.paper()));
  m_paperCB->setCurrentIndex(paperIdx >= 0 ? paperIdx : 0);
  m_customWidthSB->setValue(paperFit.customSizeMM().width());
  m_customHeightSB->setValue(paperFit.customSizeMM().height());
  const int orientationIdx = m_orientationCB->findData(static_cast<int>(paperFit.orientation()));
  m_orientationCB->setCurrentIndex(orientationIdx >= 0 ? orientationIdx : 0);
  m_topSB->setValue(paperFit.marginsMM().top());
  m_bottomSB->setValue(paperFit.marginsMM().bottom());
  m_leftSB->setValue(paperFit.marginsMM().left());
  m_rightSB->setValue(paperFit.marginsMM().right());
  m_allowShrinkCB->setChecked(paperFit.isShrinkAllowed());
  m_maxScaleSB->setValue(paperFit.maxScale());
  updateEnabled();
  m_updating = false;
}

PaperFit PaperFitWidget::paperFit() const {
  PaperFit paperFit;
  paperFit.setEnabled(isChecked());
  paperFit.setPaper(static_cast<PaperFit::Paper>(m_paperCB->currentData().toInt()));
  paperFit.setCustomSizeMM(QSizeF(m_customWidthSB->value(), m_customHeightSB->value()));
  paperFit.setOrientation(static_cast<PaperFit::Orientation>(m_orientationCB->currentData().toInt()));
  paperFit.setMarginsMM(Margins(m_leftSB->value(), m_topSB->value(), m_rightSB->value(), m_bottomSB->value()));
  paperFit.setShrinkAllowed(m_allowShrinkCB->isChecked());
  paperFit.setMaxScale(m_maxScaleSB->value());
  return paperFit;
}

void PaperFitWidget::setScaleInfo(const double scale) {
  if (scale < 0.0 || !isChecked()) {
    m_scaleLabel->hide();
    return;
  }
  m_scaleLabel->setText(tr("Scale of this page: %1 %").arg(qRound(scale * 100.0)));
  m_scaleLabel->show();
}

void PaperFitWidget::onChanged() {
  updateEnabled();
  if (!m_updating) {
    emit paperFitChanged();
  }
}

void PaperFitWidget::updateEnabled() {
  const bool custom = m_paperCB->currentData().toInt() == static_cast<int>(PaperFit::CUSTOM);
  m_customWidthSB->setEnabled(isChecked() && custom);
  m_customHeightSB->setEnabled(isChecked() && custom);
}
}  // namespace page_layout
