"""Exercise extracted-disc reads, seek offsets and device/path isolation."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
RT = ROOT/'tools/psp-recompilation-project/src/rt'

class ExtractedDiscTest(unittest.TestCase):
    def test_lookup_and_offset_read(self):
        with tempfile.TemporaryDirectory() as directory:
            p = Path(directory)
            data = p/'disc/PSP_GAME/USRDIR'
            data.mkdir(parents=True)
            (data/'TEST.ARC').write_bytes(b'0123456789')
            (data/'SECTORS.ARC').write_bytes(b'A'*2048+b'BCD'+b'E'*2048)
            (p/'test.c').write_text('''#include "iso.h"
#include <string.h>
#include <stdio.h>
int main(void) {
 uint32_t extent, size; char bytes[4] = {0};
 if (iso_lookup("disc0:/PSP_GAME/USRDIR/TEST.ARC", &extent, &size) || size != 10) return 1;
 if (iso_read(extent, 4, bytes, 3) != 3 || memcmp(bytes,"456",3)) return 2;
 if (iso_read(extent, 10, bytes, 3) != 0) return 3;
 if (!iso_lookup("disc0:/../test.c", &extent, &size)) return 4;
 if (!iso_lookup("ms0:/PSP_GAME/USRDIR/TEST.ARC", &extent, &size)) return 5;
 if (!iso_lookup("disc0:/PSP_GAME/USRDIR/MISSING", &extent, &size)) return 6;
 uint32_t sector_extent;
 if (iso_lookup("disc0:/PSP_GAME/USRDIR/SECTORS.ARC", &sector_extent, &size)) return 7;
 if (iso_read(sector_extent+1,0,bytes,3)!=3 || memcmp(bytes,"BCD",3)) return 8;
 char raw[128];
 snprintf(raw,sizeof(raw),"disc0:/sce_lbn0x%x_size0x3",sector_extent+1);
 if (iso_lookup(raw,&extent,&size) || extent!=sector_extent+1 || size!=3) return 9;
 if (iso_read(extent,0,bytes,3)!=3 || memcmp(bytes,"BCD",3)) return 10;
 snprintf(raw,sizeof(raw),"ms0:/sce_lbn0x%x_size0x3",sector_extent+1);
 if (!iso_lookup(raw,&extent,&size)) return 11;
 return 0;
}
''')
            env = dict(os.environ, PATH=str(ROOT/'tools/w64devkit/bin')+os.pathsep+os.environ['PATH'],PSP_DISC_ROOT=str(p/'disc'))
            subprocess.run([str(ROOT/'tools/w64devkit/bin/gcc.exe'),'-I'+str(RT),str(p/'test.c'),str(RT/'iso.c'),'-o',str(p/'test.exe')],env=env,check=True)
            subprocess.run([str(p/'test.exe')],env=env,check=True,timeout=5)

if __name__ == '__main__':
    unittest.main()
