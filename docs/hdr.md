# HDR output

HDR output is available with Vulkan on Windows and Linux. Enable HDR for your
display in Windows or your Linux compositor, then choose HDR in Graphics settings.

On Windows, **HDR (scRGB)** / **HDR (HDR10 PQ)** can be chosen whenever the GPU
driver offers an HDR format for the game window. Whether Windows HDR is on comes
from Windows itself (DXGI: the colour space of the monitor the window is on now),
and is checked again when the window moves to another monitor, when displays
change, and when the game regains focus. If **Use HDR** is off for that monitor
(Settings › System › Display), the Graphics page shows a warning; HDR stays
selectable, but Windows shows the picture as SDR until Use HDR is turned on.
Controls that don't apply are dimmed: the settings below the SDR / HDR choice
apply only once HDR is chosen. `data/captures/wwhd.log` records the decision in
its `[HDR]` lines: the display, the DXGI colour space, the reported peak
(MaxLuminance), the Windows SDR content brightness and the headroom.

**SDR curve in HDR** controls how the game's picture is turned into HDR. The
default, **Gamma 2.2**, matches most monitors in SDR. Try **Gamma 2.4** for darker
shadows and a TV-like look. **sRGB** restores the previous appearance. This setting
does not affect SDR output. The settings menu keeps its own brightness control.

**Sharpening (CAS)** and **Colour saturation** (Graphics, issue #746) work on the game's picture before it is
turned into HDR, so they look the same in HDR as in SDR: the HDR mapping receives an already sharpened,
in-range picture, and highlights are not sharpened into halos (see `docs/vulkan.md`, "Sharpening and colour
saturation").

**HDR format** chooses the signal sent to the display. **Auto** is best for most
setups: it uses scRGB when available, otherwise HDR10 (PQ). You can also choose
**scRGB** or **HDR10 (PQ)** to compare them. If your choice is unavailable, the game
uses the other HDR format, or SDR if neither is available. Graphics settings show
the active format and explain a fallback. Both settings take effect while playing.

Paper white controls the brightness of the game's normal whites, including its
HUD. On KDE Plasma, start with paper white 203 nits to match the desktop's SDR
brightness. KWin scales this reference by its SDR brightness setting.
Exposure adjusts overall brightness; settings-menu brightness is independent.

**Automatic peak brightness** uses paper white × HDR headroom (the display's peak
relative to the desktop's SDR white). On Linux the headroom comes from SDL; on
Windows it is the reported MaxLuminance ÷ the Windows SDR content brightness of the
window's current monitor (SDL's formula), SDL's value when Windows reports none. It follows
changes to paper white and the window's display/headroom without restarting.
For example, paper white 203 and headroom 5 give Peak 1015; on the reported KDE
setup this maps to the physical display peak of 1150 nits. Valid headroom must
be finite, greater than 1 and below 49. A ratio of about 49.26 corresponds to the
10000-nit signal limit relative to a 203-nit reference; such a report is treated as
unavailable regardless of the player's paper white. Invalid or unavailable headroom
uses 1025 nits and shows a notice. Valid Auto results are capped at 4000 nits,
the manual slider's upper limit.

Headroom is relative to the desktop's SDR white, not necessarily the game's paper
white. On Windows, for example, a 1000-nit display with Windows SDR white at 80 nits
reports headroom 12.5; paper white 240 then produces Auto Peak 3000. Match paper
white to the desktop SDR white or use manual Peak if this does not suit the display.

Auto is the default on fresh installs. Configurations with a saved manual
`hdrPeak` remain manual unless Auto was explicitly selected. Explicitly saved Auto
choices are preserved. Disabling Auto
restores your manual slider value. For manual Peak on KDE, use display peak × 203 / desktop SDR brightness
(all in nits), rather than the physical display peak alone. Other setups may
use the display's peak directly.

The game sends HDR metadata when the driver supports VK_EXT_hdr_metadata and
updates it when the settings change. Max CLL estimates the brightest mapped SDR
white or menu white for normalized SDR scans, not unused Peak headroom. For
floating-point scans that can exceed SDR white, Peak is used as a conservative
content bound instead. Mastering maximum stays at Peak.

**Highlight expansion is where the HDR effect comes from.** The game renders an
SDR picture: at 0, HDR aims to reproduce SDR rather than add brighter highlights.
For an SDR comparison, use Gamma 2.2 and exposure 0. Raising highlight expansion
makes the sun and other bright areas brighter than normal white, limited by Peak.
Start around 0.15; try 0.30 for a stronger effect. HDR cannot recover lighting that
was already clipped. Screenshots remain SDR. Compositor screenshots (for example
on KDE) are tone mapped, so judge the result on the display itself.
