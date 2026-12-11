# Viewfinder

Owned by UI (`scripts/Game/WarPhotographer/UI/WP_Viewfinder.c`). Drawn on one `CanvasWidget` while the camera is raised;
the stock binocular optics HUD is hidden for that time.

- **Frame:** 3:2 image (`WP_LensData.FRAME_ASPECT`, what the camera reports to the server), thin white border, with
  solid black strips above and below for the readouts (`m_fViewfinderTopStrip`, `m_fViewfinderBottomStrip`). At
  1080p the image shows about 87% of the rendered height, like a real finder's coverage, so the photo holds a little
  more at the top and bottom than you see.
- **Top bar** (black strip above the image): mode (`AUTO`, `A`, `S`, `M`), shutter (`1/250`), aperture (`F5.6`), `ISO 400`, and frames left beside a
  film cassette mark at the right (blinks red at `m_iViewfinderLowFrames` or fewer, `E` when empty). The value the
  adjust input changes is underlined; values the camera sets itself are dimmer. Status left of the counter: `FILM`
  (changing roll), `LENS` (changing lens), `ADV` (film not wound on).
- **Brackets and AF square:** large corner brackets mark the middle of the frame (`m_fViewfinderBracketWidth/Height`).
  The small square is the autofocus area (`WP_Autofocus.FOCUS_AREA`): white, green once
  autofocus locks. While the camera holds focus on a subject (`WP_CameraComponent.GetFocusSubject`)
  the square sits on that subject on screen and eases back to the centre when the lock ends or the subject leaves the
  frame (`m_bViewfinderTrackSubject`, `m_fViewfinderTrackRate`).
- **Exposure scale** (black strip under the image): `-3 .. +3` stops (`m_fMeterRangeEv`), marker under the reading, green within
  `m_fMeterCorrectBandEv`, blinking at the end mark when off the scale. Same number as the photo look and the scorer
  (`WP_Exposure.GetExposureError`, sign flipped so + is over-exposed).
- **Shutter:** a short blackout, like the mirror going up; refusals ("OUT OF FILM") show above the scale. With no
  real image for the shot it starts at the press and lasts `m_iViewfinderBlackoutMs`. When Capture takes an image it
  hides the whole overlay for the screenshot in the same frame, so the blackout waits (`WP_ShutterBlackout`) and
  plays once the screenshot is done, for `m_iViewfinderBlackoutAfterCaptureMs`: press, 4 to 6 clean frames, a black
  flash, the finder back. It is never drawn while the overlay is hidden for a capture, so it can't end up in the
  photo. A grab that held the screen longer than `m_iViewfinderBlackoutLateMs` skips it. Self-test: `WP_ViewfinderTests`.
- **Readability:** the photo look's exposure shift reaches the UI overlay too (PC test, 10 Dec 2026: a 55% black
  band measured 24% darker than a blown-out picture, and lighter than an under-exposed one). Only opaque black stays
  black when brightened, so the readouts sit on opaque black strips outside the image, and lines and text inside the
  image get an opaque black edge and drop shadow (`m_fViewfinderOutline`).
- **Portrait:** while `WP_CameraComponent.IsPortrait()` the image turns to 2:3 at the same height; the readouts stay
  spread over the landscape width so they don't jump, and the brackets turn with the frame.
- **Shared frame rectangle:** `WP_FilmFrame.GetRect(portrait, screenW, screenH, out x, y, w, h)` in native pixels is
  the one place the frame is worked out. The viewfinder draws from it and Capture crops the screenshot with it.
- **Capture:** `WP_Viewfinder.SetHiddenForCapture(true)` hides the whole overlay for the frames of a screenshot
  (photo look stays on); `false` brings it back.
