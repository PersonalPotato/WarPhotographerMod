# Viewfinder

Owned by UI (`scripts/Game/WarPhotographer/UI/WP_Viewfinder.c`). Drawn on one `CanvasWidget` while the camera is raised;
the stock binocular optics HUD is hidden for that time.

- **Frame:** 3:2 (`WP_LensData.FRAME_ASPECT`, what the camera reports to the server) at full screen height, thin white
  border, black outside it.
- **Top bar:** mode (`AUTO`, `A`, `S`, `M`), shutter (`1/250`), aperture (`F5.6`), `ISO 400`, and frames left beside a
  film cassette mark at the right (blinks red at `m_iViewfinderLowFrames` or fewer, `E` when empty). The value the
  adjust input changes is underlined; values the camera sets itself are dimmer. Status under the counter: `FILM`
  (changing roll), `LENS` (changing lens), `ADV` (film not wound on).
- **Brackets and AF square:** large corner brackets mark the middle of the frame (`m_fViewfinderBracketWidth/Height`).
  The small square is the autofocus area (`WP_Autofocus.FOCUS_AREA`): faint while the focus is held, white while
  autofocus hunts, green once it locks. While the camera holds focus on a subject (`WP_CameraComponent.GetFocusSubject`)
  the square sits on that subject on screen and eases back to the centre when the lock ends or the subject leaves the
  frame (`m_bViewfinderTrackSubject`, `m_fViewfinderTrackRate`).
- **Exposure scale:** `-3 .. +3` stops along the bottom (`m_fMeterRangeEv`), marker under the reading, green within
  `m_fMeterCorrectBandEv`, blinking at the end mark when off the scale. Same number as the photo look and the scorer
  (`WP_Exposure.GetExposureError`, sign flipped so + is over-exposed).
- **Shutter:** a short blackout (`m_iViewfinderBlackoutMs`); refusals ("OUT OF FILM") show above the scale.
- **Readability:** every line has a dark edge and every text a dark drop shadow (`m_fViewfinderOutline`), and the top
  bar and the exposure scale sit on translucent dark bands (`m_iViewfinderBandColor`), so the readouts stay legible
  on a blown-out or very dark picture. The overlay is a UI widget, so the photo look's exposure doesn't touch it.
