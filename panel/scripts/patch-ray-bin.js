// Point node_modules/.bin/ray(.cmd) at scripts/ray-unquote.js so that the IDE's
// "npx ray build --output '…'" works on Windows. Re-run after every yarn install (postinstall).
const fs = require('fs');
const path = require('path');
const bin = path.join(__dirname, '..', 'node_modules', '.bin');
if (fs.existsSync(path.join(bin, 'ray.cmd'))) {
  fs.writeFileSync(
    path.join(bin, 'ray.cmd'),
    '@node "%~dp0\\..\\..\\scripts\\ray-unquote.js" %*\r\n'
  );
  console.log('patched node_modules/.bin/ray.cmd');
}
