// Copyright (C) 2019  Joseph Artsimovich <joseph.artsimovich@gmail.com>, 4lex4 <4lex49@zoho.com>
// Use of this source code is governed by the GNU GPLv3 license that can be found in the LICENSE file.

#ifndef SCANTAILOR_OUTPUT_OUTPUTPROCESSINGPARAMS_H_
#define SCANTAILOR_OUTPUT_OUTPUTPROCESSINGPARAMS_H_

class QString;
class QDomDocument;
class QDomElement;

namespace output {
class OutputProcessingParams {
 public:
  OutputProcessingParams();

  explicit OutputProcessingParams(const QDomElement& el);

  QDomElement toXml(QDomDocument& doc, const QString& name) const;

  bool operator==(const OutputProcessingParams& other) const;

  bool operator!=(const OutputProcessingParams& other) const;

  bool isAutoZonesFound() const;

  void setAutoZonesFound(bool autoZonesFound);

  bool isBlackOnWhiteSetManually() const;

  void setBlackOnWhiteSetManually(bool blackOnWhiteSetManually);

  double brightness() const { return m_brightness; }
  void setBrightness(double val) { m_brightness = val; }

  double contrast() const { return m_contrast; }
  void setContrast(double val) { m_contrast = val; }

  bool autoLevels() const { return m_autoLevels; }
  void setAutoLevels(bool val) { m_autoLevels = val; }

  bool preserveFullPage() const { return m_preserveFullPage; }
  void setPreserveFullPage(bool val) { m_preserveFullPage = val; }

  bool passThrough() const { return m_passThrough; }
  void setPassThrough(bool val) { m_passThrough = val; }

 private:
  bool m_autoZonesFound;
  bool m_blackOnWhiteSetManually;
  double m_brightness;
  double m_contrast;
  bool m_autoLevels;
  bool m_passThrough;
  bool m_preserveFullPage = false;
};


inline bool output::OutputProcessingParams::isAutoZonesFound() const {
  return m_autoZonesFound;
}

inline void output::OutputProcessingParams::setAutoZonesFound(bool autoZonesFound) {
  OutputProcessingParams::m_autoZonesFound = autoZonesFound;
}

inline bool OutputProcessingParams::isBlackOnWhiteSetManually() const {
  return m_blackOnWhiteSetManually;
}

inline void OutputProcessingParams::setBlackOnWhiteSetManually(bool blackOnWhiteSetManually) {
  OutputProcessingParams::m_blackOnWhiteSetManually = blackOnWhiteSetManually;
}
}  // namespace output


#endif  // SCANTAILOR_OUTPUT_OUTPUTPROCESSINGPARAMS_H_
