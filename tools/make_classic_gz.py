"""Rebuild firmware/src/dashboard_classic_gz.h (the /classic page) from dashboard_html.h.
Run after editing dashboard_html.h:  python tools/make_classic_gz.py"""
import gzip, pathlib, re

src = pathlib.Path(__file__).resolve().parent.parent / 'firmware' / 'src'
text = (src / 'dashboard_html.h').read_text(encoding='utf-8')
html = re.search(r'R"HTML\((.*)\)HTML"', text, re.S).group(1)
trimmed = '\n'.join(line.strip() for line in html.splitlines() if line.strip())
gz = gzip.compress(trimmed.encode('utf-8'), 9, mtime=0)
rows = [',' .join(f'0x{b:02x}' for b in gz[i:i + 20]) for i in range(0, len(gz), 20)]
out = (f'// Generated from dashboard_html.h (the /classic page), whitespace-trimmed and gzipped: '
       f'{len(html)} -> {len(gz)} bytes. Do not edit.\n#pragma once\n#include <pgmspace.h>\n#include <stddef.h>\n\n'
       'static const unsigned char DASHBOARD_CLASSIC_GZ[] PROGMEM = {\n  ' + ',\n  '.join(rows) +
       '\n};\nstatic const size_t DASHBOARD_CLASSIC_GZ_LEN = sizeof(DASHBOARD_CLASSIC_GZ);\n')
(src / 'dashboard_classic_gz.h').write_text(out, encoding='utf-8', newline='\n')
print('dashboard_classic_gz.h:', len(gz), 'bytes')
