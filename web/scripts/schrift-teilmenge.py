# Erzeugt web/public/schrift/RobotoSlab-Bold.woff2: Strichstärke 700 aus der variablen Roboto Slab, nur deutsche Zeichen.
# Quelle: https://github.com/google/fonts, Ordner apache/robotoslab, Stand 369504809965ab8a0e467ad1f2d00ea07eefe1d0 (Apache-2.0).
# Braucht fontTools und woff2_compress. Aufruf: python3 schrift-teilmenge.py "RobotoSlab[wght].ttf" <Ziel.woff2>
import pathlib
import shutil
import subprocess
import sys
import tempfile

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

# Druckbares ASCII, Umlaute und ß, deutsche Anführungszeichen, Striche, Auslassung und wenige Zeichen aus Überschriften.
ZEICHEN = ''.join(map(chr, range(0x20, 0x7f))) + ' ÄÖÜäöüẞßé§°±·×½¾–—‘’‚“”„…€−'

quelle, ziel = sys.argv[1:3]
schrift = instancer.instantiateVariableFont(TTFont(quelle), {'wght': 700})
auswahl = subset.Options()
auswahl.layout_features = ['kern', 'liga', 'tnum', 'lnum']
auswahl.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]
teil = subset.Subsetter(auswahl)
teil.populate(text=ZEICHEN)
teil.subset(schrift)
with tempfile.TemporaryDirectory() as ordner:
    ttf = pathlib.Path(ordner, 'teil.ttf')
    schrift.save(ttf)
    subprocess.run(['woff2_compress', str(ttf)], check=True, capture_output=True)
    shutil.copyfile(ttf.with_suffix('.woff2'), ziel)
