#!/usr/bin/env node
// Runs the Ray CLI with quotes stripped from the arguments.
// The Tuya MiniApp IDE builds the release command as  --output 'D:/…/dist/tuya-release'
// (PowerShell quoting), but runs it through cmd.exe, which keeps the single quotes, so
// raypack gets a path that starts with ' and the Preview/Upload build fails.
const { spawnSync } = require('child_process');
const path = require('path');

const args = process.argv.slice(2).map(a => {
  const m = /^'(.*)'$/s.exec(a) || /^"(.*)"$/s.exec(a);
  return m ? m[1].replace(/''/g, "'") : a;
});
const cli = path.join(__dirname, '..', 'node_modules', '@ray-js', 'cli', 'bin', 'ray');
const r = spawnSync(process.execPath, [cli, ...args], { stdio: 'inherit' });
process.exit(r.status == null ? 1 : r.status);
