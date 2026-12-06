// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#ifndef SCANTAILOR_PAGE_LAYOUT_PAPERFIT_H_
#define SCANTAILOR_PAGE_LAYOUT_PAPERFIT_H_

#include <QDomDocument>
#include <QDomElement>
#include <QSizeF>
#include <QString>
#include <algorithm>
#include <cmath>

#include "Margins.h"

namespace page_layout {
/**
 * \brief Scales the selected content so that it fills a sheet of paper.
 *
 * When enabled, the page is no longer "content + margins" at the content's
 * physical size.  Instead the output page has exactly the paper size, and the
 * content is scaled (preserving its aspect ratio) to fill the area inside the
 * paper margins.  The paper margins are millimetres on the paper.
 *
 * Header-only: core's DefaultParams embeds it, and core can't link back to
 * the page_layout library.
 */
class PaperFit {
 public:
  enum Paper { A3, A4, A5, B4, B5, B6, LETTER, LEGAL, CUSTOM };
  enum Orientation { AUTO, PORTRAIT, LANDSCAPE };

  static constexpr double kDefaultMaxScale = 4.0;

  PaperFit()
      : m_enabled(false),
        m_paper(A4),
        m_customSizeMM(210.0, 297.0),
        m_orientation(AUTO),
        m_marginsMM(15.0, 15.0, 15.0, 15.0),
        m_allowShrink(true),
        m_maxScale(kDefaultMaxScale) {}

  explicit PaperFit(const QDomElement& el) : PaperFit() {
    if (el.isNull()) {
      return;
    }
    m_enabled = el.attribute("enabled") == "1";
    m_paper = paperFromString(el.attribute("paper"));
    m_customSizeMM = QSizeF(el.attribute("customWidth", "210").toDouble(), el.attribute("customHeight", "297").toDouble());
    m_orientation = orientationFromString(el.attribute("orientation"));
    const QDomElement marginsEl(el.namedItem("margins").toElement());
    if (!marginsEl.isNull()) {
      m_marginsMM = Margins(marginsEl);
    }
    m_allowShrink = el.attribute("allowShrink", "1") == "1";
    bool ok = false;
    const double maxScale = el.attribute("maxScale").toDouble(&ok);
    m_maxScale = (ok && maxScale >= 1.0) ? maxScale : kDefaultMaxScale;
  }

  QDomElement toXml(QDomDocument& doc, const QString& name) const {
    QDomElement el(doc.createElement(name));
    el.setAttribute("enabled", m_enabled ? "1" : "0");
    el.setAttribute("paper", paperToString(m_paper));
    el.setAttribute("customWidth", QString::number(m_customSizeMM.width()));
    el.setAttribute("customHeight", QString::number(m_customSizeMM.height()));
    el.setAttribute("orientation", orientationToString(m_orientation));
    el.appendChild(m_marginsMM.toXml(doc, "margins"));
    el.setAttribute("allowShrink", m_allowShrink ? "1" : "0");
    el.setAttribute("maxScale", QString::number(m_maxScale));
    return el;
  }

  bool isEnabled() const { return m_enabled; }
  void setEnabled(bool enabled) { m_enabled = enabled; }

  Paper paper() const { return m_paper; }
  void setPaper(Paper paper) { m_paper = paper; }

  const QSizeF& customSizeMM() const { return m_customSizeMM; }
  void setCustomSizeMM(const QSizeF& size) { m_customSizeMM = size; }

  Orientation orientation() const { return m_orientation; }
  void setOrientation(Orientation orientation) { m_orientation = orientation; }

  /** Margins on the paper, in millimetres. */
  const Margins& marginsMM() const { return m_marginsMM; }
  void setMarginsMM(const Margins& margins) { m_marginsMM = margins; }

  /** Whether content larger than the paper may be shrunk to fit it. */
  bool isShrinkAllowed() const { return m_allowShrink; }
  void setShrinkAllowed(bool allow) { m_allowShrink = allow; }

  /** Upper bound on enlargement. */
  double maxScale() const { return m_maxScale; }
  void setMaxScale(double maxScale) { m_maxScale = std::max(1.0, maxScale); }

  /** Portrait size of a paper, in millimetres. */
  static QSizeF paperSizeMM(Paper paper) {
    switch (paper) {
      case A3:
        return QSizeF(297.0, 420.0);
      case A4:
        return QSizeF(210.0, 297.0);
      case A5:
        return QSizeF(148.0, 210.0);
      case B4:
        return QSizeF(257.0, 364.0);  // JIS
      case B5:
        return QSizeF(182.0, 257.0);  // JIS
      case B6:
        return QSizeF(128.0, 182.0);  // JIS
      case LETTER:
        return QSizeF(215.9, 279.4);
      case LEGAL:
        return QSizeF(215.9, 355.6);
      case CUSTOM:
        break;
    }
    return QSizeF();
  }

  static QString paperDisplayName(Paper paper) {
    switch (paper) {
      case A3:
        return "A3";
      case A4:
        return "A4";
      case A5:
        return "A5";
      case B4:
        return "B4 (JIS)";
      case B5:
        return "B5 (JIS)";
      case B6:
        return "B6 (JIS)";
      case LETTER:
        return "Letter";
      case LEGAL:
        return "Legal";
      case CUSTOM:
        return "Custom";
    }
    return QString();
  }

  /**
   * \brief The paper size with the orientation resolved.
   *
   * AUTO picks landscape for content wider than it is tall.
   */
  QSizeF resolvedPaperSizeMM(const QSizeF& contentSizeMm) const {
    QSizeF size = (m_paper == CUSTOM) ? m_customSizeMM : paperSizeMM(m_paper);
    if (size.width() <= 0.0 || size.height() <= 0.0) {
      size = paperSizeMM(A4);
    }
    const QSizeF portrait(std::min(size.width(), size.height()), std::max(size.width(), size.height()));
    const QSizeF landscape(portrait.height(), portrait.width());
    switch (m_orientation) {
      case PORTRAIT:
        return portrait;
      case LANDSCAPE:
        return landscape;
      case AUTO:
        break;
    }
    if (contentSizeMm.width() > contentSizeMm.height()) {
      return landscape;
    }
    return portrait;
  }

  /** The area of the paper inside the margins, never smaller than 1 mm. */
  QSizeF printableSizeMM(const QSizeF& paperSizeMm) const {
    return QSizeF(std::max(1.0, paperSizeMm.width() - m_marginsMM.left() - m_marginsMM.right()),
                  std::max(1.0, paperSizeMm.height() - m_marginsMM.top() - m_marginsMM.bottom()));
  }

  /**
   * \brief The factor that maps the content's physical size onto the paper.
   *
   * Preserves the aspect ratio, honours isShrinkAllowed() and maxScale().
   * Returns 1.0 for empty content.
   */
  double calcScale(const QSizeF& contentSizeMm) const {
    if (contentSizeMm.width() <= 0.0 || contentSizeMm.height() <= 0.0) {
      return 1.0;
    }
    const QSizeF printable(printableSizeMM(resolvedPaperSizeMM(contentSizeMm)));
    double scale = std::min(printable.width() / contentSizeMm.width(), printable.height() / contentSizeMm.height());
    scale = std::min(scale, m_maxScale);
    if (!m_allowShrink) {
      scale = std::max(scale, 1.0);
    }
    if (!std::isfinite(scale) || scale <= 0.0) {
      return 1.0;
    }
    return scale;
  }

  bool operator==(const PaperFit& other) const {
    return m_enabled == other.m_enabled && m_paper == other.m_paper && m_customSizeMM == other.m_customSizeMM
           && m_orientation == other.m_orientation && marginsEqual(m_marginsMM, other.m_marginsMM)
           && m_allowShrink == other.m_allowShrink && m_maxScale == other.m_maxScale;
  }

  bool operator!=(const PaperFit& other) const { return !(*this == other); }

  static QString paperToString(Paper paper) {
    switch (paper) {
      case A3:
        return "A3";
      case A4:
        return "A4";
      case A5:
        return "A5";
      case B4:
        return "B4";
      case B5:
        return "B5";
      case B6:
        return "B6";
      case LETTER:
        return "letter";
      case LEGAL:
        return "legal";
      case CUSTOM:
        return "custom";
    }
    return "A4";
  }

  static Paper paperFromString(const QString& str) {
    for (Paper paper : {A3, A4, A5, B4, B5, B6, LETTER, LEGAL, CUSTOM}) {
      if (str == paperToString(paper)) {
        return paper;
      }
    }
    return A4;
  }

  static QString orientationToString(Orientation orientation) {
    switch (orientation) {
      case PORTRAIT:
        return "portrait";
      case LANDSCAPE:
        return "landscape";
      case AUTO:
        break;
    }
    return "auto";
  }

  static Orientation orientationFromString(const QString& str) {
    if (str == "portrait") {
      return PORTRAIT;
    }
    if (str == "landscape") {
      return LANDSCAPE;
    }
    return AUTO;
  }

 private:
  static bool marginsEqual(const Margins& a, const Margins& b) {
    return a.left() == b.left() && a.top() == b.top() && a.right() == b.right() && a.bottom() == b.bottom();
  }

  bool m_enabled;
  Paper m_paper;
  QSizeF m_customSizeMM;
  Orientation m_orientation;
  Margins m_marginsMM;
  bool m_allowShrink;
  double m_maxScale;
};
}  // namespace page_layout
#endif  // SCANTAILOR_PAGE_LAYOUT_PAPERFIT_H_
