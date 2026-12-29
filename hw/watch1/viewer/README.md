# KUT-1 3D viewer (three.js)

Open `index.html` through a local web server
(`python3 -m http.server 8791 --directory hw/watch1/viewer`), then
`http://127.0.0.1:8791/`. It shows board P131 and the 14.74 mm case as of 2026-12-29 (KiCad model plus
package bodies from `build_assets.py`), the A10 case, the back flex, the
display stack and the leather strap from the collection photo, with
explode, part groups, tap-to-name and a Ti / bronze / 316L material switch.
URL options: `?only=Board&hide=Strap&ex=0.5&dir=x,y,z&dist=80`.

`build_assets.py` regenerates `assets/` (`SKIP_EXPORT=1` reuses the board
glb). The strap glb comes from `../render/strap_real.py`. Needs WebGL: a
real browser, not headless Chromium.
