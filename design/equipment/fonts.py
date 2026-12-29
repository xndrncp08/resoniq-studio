"""Cut the static faces Studio embeds from the variable originals."""
import pathlib, sys
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
src, out = map(pathlib.Path, sys.argv[1:3]); out.mkdir(parents=True, exist_ok=True)
faces = [("archivo_Archivo.ttf", "Archivo-Regular", 420, 100), ("archivo_Archivo.ttf", "Archivo-SemiBold", 620, 100),
         ("archivo_Archivo-Italic.ttf", "Archivo-Italic", 420, 100), ("archivo_Archivo.ttf", "Archivo-Expanded", 620, 125),
         ("martianmono_MartianMono.ttf", "MartianMono-Regular", 400, 80), ("martianmono_MartianMono.ttf", "MartianMono-SemiBold", 600, 80)]
for f, name, wght, wdth in faces:
    t = instantiateVariableFont(TTFont(src / f), {"wght": wght, "wdth": wdth}, inplace=False)
    # Each cut is its own family: JUCE and Core Text would merge same-named ones.
    for rec in t["name"].names:
        if rec.nameID in (1, 16): rec.string = "Resoniq " + name.replace("-", " ")
        if rec.nameID in (2, 17): rec.string = "Regular"
        if rec.nameID == 4: rec.string = "Resoniq " + name.replace("-", " ")
        if rec.nameID == 6: rec.string = "Resoniq" + name
    t.save(out / f"{name}.ttf"); print(name, (out / f"{name}.ttf").stat().st_size // 1024, "KB")
