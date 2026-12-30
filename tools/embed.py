Import("env")
import gzip
from pathlib import Path
root=Path(env.subst("$PROJECT_DIR"))
out=root/"include"/"Embedded.h"
data=gzip.compress((root/"portal/index.html").read_bytes(),mtime=0)
cert=(root/"include/ISRG_Root_X1.pem").read_text()
text='#pragma once\nstatic const unsigned char page[] PROGMEM={'+','.join(map(str,data))+'};\nstatic const char ca[] PROGMEM=R"PEM('+cert+')PEM";\n'
if not out.exists() or out.read_text()!=text: out.write_text(text)
