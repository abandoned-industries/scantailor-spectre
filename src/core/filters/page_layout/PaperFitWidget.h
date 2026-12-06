// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#ifndef SCANTAILOR_PAGE_LAYOUT_PAPERFITWIDGET_H_
#define SCANTAILOR_PAGE_LAYOUT_PAPERFITWIDGET_H_

#include <QGroupBox>

#include "PaperFit.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;

namespace page_layout {
/**
 * \brief Edits a PaperFit.  Shared by the Margins stage and the default
 *        parameters dialog.  All lengths are millimetres.
 */
class PaperFitWidget : public QGroupBox {
  Q_OBJECT
 public:
  explicit PaperFitWidget(QWidget* parent = nullptr);

  void setPaperFit(const PaperFit& paperFit);

  PaperFit paperFit() const;

  /** Shows the scale that the current page gets, or hides it for a negative value. */
  void setScaleInfo(double scale);

 signals:
  void paperFitChanged();

 private slots:
  void onChanged();

 private:
  void updateEnabled();

  QComboBox* m_paperCB;
  QDoubleSpinBox* m_customWidthSB;
  QDoubleSpinBox* m_customHeightSB;
  QComboBox* m_orientationCB;
  QDoubleSpinBox* m_topSB;
  QDoubleSpinBox* m_bottomSB;
  QDoubleSpinBox* m_leftSB;
  QDoubleSpinBox* m_rightSB;
  QCheckBox* m_allowShrinkCB;
  QDoubleSpinBox* m_maxScaleSB;
  QLabel* m_scaleLabel;
  bool m_updating;
};
}  // namespace page_layout
#endif  // SCANTAILOR_PAGE_LAYOUT_PAPERFITWIDGET_H_
