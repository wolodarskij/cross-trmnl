#pragma once

#include <GfxRenderer.h>

#include "CrossPointSettings.h"

// SETTINGS.orientation is the one screen orientation of the device: the reader,
// the home screen and every menu render in it.
namespace ScreenOrientation {

inline GfxRenderer::Orientation toRenderer(const uint8_t orientation) {
  switch (orientation) {
    case CrossPointSettings::ORIENTATION::LANDSCAPE_CW:
      return GfxRenderer::Orientation::LandscapeClockwise;
    case CrossPointSettings::ORIENTATION::INVERTED:
      return GfxRenderer::Orientation::PortraitInverted;
    case CrossPointSettings::ORIENTATION::LANDSCAPE_CCW:
      return GfxRenderer::Orientation::LandscapeCounterClockwise;
    case CrossPointSettings::ORIENTATION::PORTRAIT:
    default:
      return GfxRenderer::Orientation::Portrait;
  }
}

// Applies the saved orientation to the renderer.
inline void apply(GfxRenderer& renderer) { renderer.setOrientation(toRenderer(SETTINGS.orientation)); }

// True when the orientation is saved and applied already.
inline bool isCurrent(const GfxRenderer& renderer, const uint8_t orientation) {
  const uint8_t value = orientation % CrossPointSettings::ORIENTATION_COUNT;
  return SETTINGS.orientation == value && renderer.getOrientation() == toRenderer(value);
}

// Saves a new orientation and applies it. Returns false when it did not change.
inline bool set(GfxRenderer& renderer, const uint8_t orientation) {
  const uint8_t value = orientation % CrossPointSettings::ORIENTATION_COUNT;
  if (isCurrent(renderer, value)) return false;
  if (SETTINGS.orientation != value) {
    SETTINGS.orientation = value;
    SETTINGS.saveToFile();
  }
  apply(renderer);
  return true;
}

// Orientation for a full-screen image. An image with the aspect of the screen
// orientation renders in it; else portrait images render in Portrait and
// landscape images in Landscape CCW, the native panel orientation.
inline GfxRenderer::Orientation forImage(const bool landscapeImage) {
  const uint8_t orientation = SETTINGS.orientation;
  if (landscapeImage) {
    return orientation == CrossPointSettings::ORIENTATION::LANDSCAPE_CW
               ? GfxRenderer::Orientation::LandscapeClockwise
               : GfxRenderer::Orientation::LandscapeCounterClockwise;
  }
  return orientation == CrossPointSettings::ORIENTATION::INVERTED ? GfxRenderer::Orientation::PortraitInverted
                                                                  : GfxRenderer::Orientation::Portrait;
}

inline uint8_t next(const uint8_t orientation) {
  return static_cast<uint8_t>((orientation + 1) % CrossPointSettings::ORIENTATION_COUNT);
}

inline uint8_t previous(const uint8_t orientation) {
  return static_cast<uint8_t>((orientation + CrossPointSettings::ORIENTATION_COUNT - 1) %
                              CrossPointSettings::ORIENTATION_COUNT);
}

}  // namespace ScreenOrientation
