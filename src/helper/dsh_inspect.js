'use strict';
/*
 * dsh_inspect.js - read-only inspector for DeepSeek Harness session logs.
 *
 * Usage: node dsh_inspect.js <sessions-root>
 *
 * Emits NDJSON on stdout:
 *   {"t":"start","total":N}
 *   {"t":"s","id":"session-...","file":"...","parent":null,
 *    "createdAt":123,"cwd":"...","depth":0,"title":"...","lastTime":123,
 *    "attachments":["<64-hex>", ...],"error":null}
 *   {"t":"done","count":N,"errors":N}
 *
 * Each session log (session*.jsonl.zstd) is a concatenation of independent
 * Zstandard frames.  Node's zstdDecompressSync decodes one frame, so the
 * frame scanner below splits the container first (the same structural rules
 * DSH's own persistence backend uses).
 */

const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const ZSTD_MAGIC = 0xFD2FB528;
const needle = Buffer.from('"attachmentId":"sha256:');
const needleLoose = Buffer.from('attachmentId');

function emit(obj) {
  try {
    process.stdout.write(JSON.stringify(obj) + '\n');
  } catch (_) {
    /* stdout closed */
  }
}

function hasZstd() {
  return typeof zlib.zstdDecompressSync === 'function';
}

/** Split a concatenated Zstandard container into complete frame ranges. */
function frameRanges(buffer) {
  const frames = [];
  let offset = 0;
  while (offset < buffer.length) {
    const start = offset;
    if (buffer.length - offset < 4) break;
    if (buffer.readUInt32LE(offset) !== ZSTD_MAGIC) break;
    offset += 4;
    if (offset >= buffer.length) break;
    const descriptor = buffer.readUInt8(offset);
    offset += 1;
    if ((descriptor & 0x18) !== 0) break;
    const contentSizeFlag = descriptor >>> 6;
    const singleSegment = (descriptor & 0x20) !== 0;
    const checksum = (descriptor & 0x04) !== 0;
    const dictionaryFlag = descriptor & 0x03;
    const dictionaryBytes = dictionaryFlag === 3 ? 4 : dictionaryFlag;
    const contentSizeBytes = contentSizeFlag === 0
      ? (singleSegment ? 1 : 0)
      : (1 << contentSizeFlag);
    const headerBytes = (singleSegment ? 0 : 1) + dictionaryBytes + contentSizeBytes;
    if (buffer.length - offset < headerBytes) break;
    offset += headerBytes;
    let ok = false;
    for (;;) {
      if (buffer.length - offset < 3) { ok = false; break; }
      const blockHeader = buffer.readUIntLE(offset, 3);
      offset += 3;
      const lastBlock = (blockHeader & 1) !== 0;
      const blockType = (blockHeader >>> 1) & 0x03;
      const blockSize = blockHeader >>> 3;
      if (blockType === 0x03) { ok = false; break; }
      const payloadBytes = blockType === 0x01 ? 1 : blockSize;
      if (buffer.length - offset < payloadBytes) { ok = false; break; }
      offset += payloadBytes;
      if (lastBlock) { ok = true; break; }
    }
    if (!ok) break;
    if (checksum) {
      if (buffer.length - offset < 4) break;
      offset += 4;
    }
    frames.push([start, offset]);
  }
  return frames;
}

function collectLogs(dir, out, depth) {
  if (depth > 6) return;
  let entries;
  try {
    entries = fs.readdirSync(dir, { withFileTypes: true });
  } catch (_) {
    return;
  }
  for (const entry of entries) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      collectLogs(full, out, depth + 1);
    } else if (entry.isFile() && /^session.*\.jsonl\.zstd$/i.test(entry.name)) {
      out.push(full);
    }
  }
}

function extractAttachments(text, set) {
  if (text.indexOf('attachmentId') < 0) return;
  const re = /"attachmentId"\s*:\s*"sha256:([0-9a-f]{64})"/g;
  let m;
  while ((m = re.exec(text))) set.add(m[1]);
}

function firstPromptOf(obj) {
  try {
    const content = obj && obj.data && obj.data.content;
    if (!Array.isArray(content)) return null;
    for (const part of content) {
      if (part && part.type === 'text' && typeof part.text === 'string') {
        const text = part.text.replace(/\s+/g, ' ').trim();
        if (text) return text.slice(0, 80);
      }
    }
  } catch (_) { /* ignore */ }
  return null;
}

function inspectLog(logFile) {
  const id = path.basename(path.dirname(logFile));
  const result = {
    t: 's', id, file: logFile, parent: null, createdAt: null, cwd: null,
    depth: null, title: null, lastTime: null, attachments: [], error: null,
  };
  let buffer;
  try {
    buffer = fs.readFileSync(logFile);
  } catch (err) {
    result.error = 'read: ' + err.message;
    return result;
  }
  const frames = frameRanges(buffer);
  let header = null;
  let title = null;
  let firstPrompt = null;
  let lastTime = 0;
  const attachments = new Set();
  let decodeErrors = 0;
  for (const [a, b] of frames) {
    let text;
    try {
      text = zlib.zstdDecompressSync(buffer.subarray(a, b)).toString('utf8');
    } catch (_) {
      decodeErrors += 1;
      continue;
    }
    if (!header) {
      const nl = text.indexOf('\n');
      const firstLine = nl >= 0 ? text.slice(0, nl) : text;
      try {
        const obj = JSON.parse(firstLine);
        if (obj && obj.type === 'session') header = obj;
      } catch (_) { /* not a header frame */ }
    }
    extractAttachments(text, attachments);
    const lines = text.split('\n');
    for (const line of lines) {
      if (!line) continue;
      if (line.indexOf('"time":') >= 0) {
        const m = /"time":(\d+)/.exec(line);
        if (m) {
          const t = Number(m[1]);
          if (t > lastTime) lastTime = t;
        }
      }
      if (line.indexOf('"type":"session/title"') >= 0) {
        try {
          const obj = JSON.parse(line);
          if (obj && obj.data && typeof obj.data.title === 'string') title = obj.data.title;
        } catch (_) { /* ignore */ }
      } else if (!firstPrompt && line.indexOf('"type":"user/message"') >= 0) {
        try {
          firstPrompt = firstPromptOf(JSON.parse(line));
        } catch (_) { /* ignore */ }
      }
    }
  }
  if (header) {
    result.id = typeof header.id === 'string' ? header.id : id;
    result.parent = header.parentSession || header.parent || null;
    result.createdAt = typeof header.createdAt === 'number' ? header.createdAt : null;
    result.cwd = typeof header.cwd === 'string' ? header.cwd : null;
    result.depth = typeof header.delegationDepth === 'number' ? header.delegationDepth : null;
  }
  result.title = title || firstPrompt || null;
  result.lastTime = lastTime > 0 ? lastTime : null;
  result.attachments = Array.from(attachments);
  if (decodeErrors > 0) result.error = 'decode-errors:' + decodeErrors;
  if (frames.length === 0) result.error = result.error || 'no-complete-frames';
  return result;
}

function main() {
  const root = process.argv[2];
  if (!root) {
    process.stderr.write('usage: node dsh_inspect.js <sessions-root>\n');
    process.exit(2);
  }
  if (!hasZstd()) {
    process.stderr.write('this Node.js lacks zlib.zstdDecompressSync (need >= 22.15)\n');
    process.exit(3);
  }
  let stat;
  try {
    stat = fs.statSync(root);
  } catch (_) {
    process.stderr.write('sessions root not found: ' + root + '\n');
    process.exit(4);
  }
  if (!stat.isDirectory()) {
    process.stderr.write('not a directory: ' + root + '\n');
    process.exit(4);
  }
  const logs = [];
  collectLogs(root, logs, 0);
  logs.sort();
  emit({ t: 'start', total: logs.length });
  let errors = 0;
  for (const log of logs) {
    const r = inspectLog(log);
    if (r.error) errors += 1;
    emit(r);
  }
  emit({ t: 'done', count: logs.length, errors });
  process.exit(0);
}

main();
