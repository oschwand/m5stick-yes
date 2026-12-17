import { t as __exportAll } from "./rolldown-runtime-D7D4PA-g.mjs";
import { c as ValidationError, n as emitWarning, r as formatWarning, s as ParseError } from "./diagnostics-0UJb7T5a.mjs";
import { n as createFile, t as createDir } from "./virtual-fs-U1E30oUT.mjs";
//#region src/littlefs/constants.ts
const LFS_DISK_VERSION = 131073;
const LFS_FILE_MAX = 2147483647;
const LFS_ATTR_MAX = 1022;
const LFS_BLOCK_NULL = 4294967295;
const LFS_TYPE_CRC = 1280;
const LFS_TYPE_SOFTTAIL = 1536;
const LFS_TYPE_HARDTAIL = 1537;
const LFS_TYPE_CCRC = 1280;
const LFS_MAGIC = new TextEncoder().encode("littlefs");
const CRC_RTABLE = new Uint32Array([
	0,
	498536548,
	997073096,
	651767980,
	1994146192,
	1802195444,
	1303535960,
	1342533948,
	3988292384,
	4027552580,
	3604390888,
	3412177804,
	2607071920,
	2262029012,
	2685067896,
	3183342108
]);
function lfsCrc32(data, crc = 4294967295) {
	for (let i = 0; i < data.length; i++) {
		crc = crc >>> 4 ^ CRC_RTABLE[(crc ^ data[i]) & 15];
		crc = crc >>> 4 ^ CRC_RTABLE[(crc ^ data[i] >>> 4) & 15];
	}
	return crc >>> 0;
}
/** Build a 32-bit metadata tag (valid bit = 0). */
function mkTag(type3, id, size) {
	return ((type3 & 2047) << 20 | (id & 1023) << 10 | size & 1023) >>> 0;
}
function tagType3(tag) {
	return tag >>> 20 & 2047;
}
function tagType1(tag) {
	return tag >>> 28 & 7;
}
function tagChunk(tag) {
	return tag >>> 20 & 255;
}
function tagId(tag) {
	return tag >>> 10 & 1023;
}
function tagSize(tag) {
	return tag & 1023;
}
function tagIsValid(tag) {
	return tag !== 0 && (tag & 2147483648) === 0;
}
function tagIsDelete(tag) {
	return tagSize(tag) === 1023;
}
/** The total on-disk size of a tag entry: 4 (tag) + data length. */
function tagDsize(tag) {
	return 4 + (tagIsDelete(tag) ? 0 : tagSize(tag));
}
function writeU32le(buf, offset, value) {
	buf[offset] = value & 255;
	buf[offset + 1] = value >>> 8 & 255;
	buf[offset + 2] = value >>> 16 & 255;
	buf[offset + 3] = value >>> 24 & 255;
}
function readU32le(buf, offset) {
	return (buf[offset] | buf[offset + 1] << 8 | buf[offset + 2] << 16 | buf[offset + 3] << 24) >>> 0;
}
function writeU32be(buf, offset, value) {
	buf[offset] = value >>> 24 & 255;
	buf[offset + 1] = value >>> 16 & 255;
	buf[offset + 2] = value >>> 8 & 255;
	buf[offset + 3] = value & 255;
}
function readU32be(buf, offset) {
	return (buf[offset] << 24 | buf[offset + 1] << 16 | buf[offset + 2] << 8 | buf[offset + 3]) >>> 0;
}
/** Count trailing zeros of a 32-bit integer. Returns 32 for 0. */
function ctz32(n) {
	if (n === 0) return 32;
	let c = 0;
	n = n >>> 0;
	while ((n & 1) === 0) {
		n >>>= 1;
		c++;
	}
	return c;
}
/** Number of skip-list pointers stored at index `n` (0-based). Block 0 has 0. */
function ctzPointerCount(n) {
	return n === 0 ? 0 : ctz32(n) + 1;
}
/** Usable data bytes in a CTZ block at index `n`, given `blockSize`. */
function ctzBlockDataSize(n, blockSize) {
	return blockSize - 4 * ctzPointerCount(n);
}
function buildConfig(input) {
	const blockSize = input.blockSize ?? 4096;
	const readSize = input.readSize ?? 16;
	const progSize = input.progSize ?? 16;
	const nameMax = input.nameMax ?? 255;
	const fileMax = input.fileMax ?? 2147483647;
	const attrMax = input.attrMax ?? 1022;
	const blockCycles = input.blockCycles ?? 512;
	if (!Number.isInteger(blockSize) || blockSize <= 0) throw new ValidationError(`littlefs block size must be a positive integer, got ${blockSize}`);
	if (!Number.isInteger(readSize) || readSize <= 0) throw new ValidationError(`littlefs read size must be a positive integer, got ${readSize}`);
	if (!Number.isInteger(progSize) || progSize <= 0) throw new ValidationError(`littlefs prog size must be a positive integer, got ${progSize}`);
	if (blockSize % readSize !== 0) throw new ValidationError(`littlefs block size ${blockSize} must be a multiple of read size ${readSize}`);
	if (blockSize % progSize !== 0) throw new ValidationError(`littlefs block size ${blockSize} must be a multiple of prog size ${progSize}`);
	if (blockSize < 104) throw new ValidationError(`littlefs block size ${blockSize} is too small; minimum is 104`);
	if (!Number.isInteger(nameMax) || nameMax < 0 || nameMax > 1022) throw new ValidationError(`littlefs name_max must be 0..${LFS_ATTR_MAX}, got ${nameMax}`);
	if (!Number.isInteger(fileMax) || fileMax < 0 || fileMax > 2147483647) throw new ValidationError(`littlefs file_max must be 0..${LFS_FILE_MAX}, got ${fileMax}`);
	if (!Number.isInteger(attrMax) || attrMax < 0 || attrMax > 1022) throw new ValidationError(`littlefs attr_max must be 0..${LFS_ATTR_MAX}, got ${attrMax}`);
	if (input.imageSize % blockSize !== 0) throw new ValidationError(`littlefs image size ${input.imageSize} must be a multiple of block size ${blockSize}`);
	const blockCount = input.imageSize / blockSize;
	if (blockCount < 2) throw new ValidationError("littlefs requires at least 2 blocks");
	const cacheSize = blockSize;
	const inlineMax = input.inlineMax ?? Math.min(cacheSize, attrMax, Math.floor(blockSize / 8));
	const inlineMaxLimit = Math.min(cacheSize, attrMax, Math.floor(blockSize / 8));
	if (!Number.isInteger(inlineMax) || inlineMax < 0 || inlineMax > inlineMaxLimit) throw new ValidationError(`littlefs inline_max must be 0..${inlineMaxLimit}, got ${inlineMax}`);
	return {
		blockSize,
		blockCount,
		readSize,
		progSize,
		nameMax,
		fileMax,
		attrMax,
		inlineMax,
		blockCycles
	};
}
//#endregion
//#region src/littlefs/writer.ts
function buildSuperblockEntries(config) {
	const sb = new Uint8Array(24);
	writeU32le(sb, 0, LFS_DISK_VERSION);
	writeU32le(sb, 4, config.blockSize);
	writeU32le(sb, 8, config.blockCount);
	writeU32le(sb, 12, config.nameMax);
	writeU32le(sb, 16, config.fileMax);
	writeU32le(sb, 20, config.attrMax);
	return [{
		type3: 255,
		id: 0,
		data: LFS_MAGIC
	}, {
		type3: 513,
		id: 0,
		data: sb
	}];
}
var BlockAllocator = class {
	blockCount;
	next;
	constructor(blockCount, startBlock = 2) {
		this.blockCount = blockCount;
		this.next = startBlock;
	}
	alloc() {
		if (this.next >= this.blockCount) throw new Error("littlefs: no space left on device");
		return this.next++;
	}
	allocPair() {
		return [this.alloc(), this.alloc()];
	}
};
function buildCommit(revisionCount, entries, progSize, blockSize) {
	const block = new Uint8Array(blockSize).fill(255);
	let off = 0;
	writeU32le(block, off, revisionCount);
	off += 4;
	let crc = lfsCrc32(block.subarray(0, 4));
	let prevTag = 4294967295;
	for (const entry of entries) {
		const tag = mkTag(entry.type3, entry.id, entry.data.length);
		const storedTag = (tag ^ prevTag) >>> 0;
		writeU32be(block, off, storedTag);
		crc = lfsCrc32(block.subarray(off, off + 4), crc);
		off += 4;
		if (entry.data.length > 0) {
			block.set(entry.data, off);
			crc = lfsCrc32(block.subarray(off, off + entry.data.length), crc);
			off += entry.data.length;
		}
		prevTag = tag;
	}
	const crcPadding = progSize > 1 ? (progSize - (off + 8) % progSize) % progSize : 0;
	const storedCrcTag = (mkTag(LFS_TYPE_CRC, 1023, 4 + crcPadding) ^ prevTag) >>> 0;
	writeU32be(block, off, storedCrcTag);
	crc = lfsCrc32(block.subarray(off, off + 4), crc);
	off += 4;
	writeU32le(block, off, crc);
	off += 4;
	off += crcPadding;
	if (off > blockSize) throw new Error(`littlefs: commit overflows block (${off} bytes in ${blockSize}-byte block)`);
	return block;
}
function writeMetaPair(image, pair, revisionCount, entries, config) {
	const commit = buildCommit(revisionCount, entries, config.progSize, config.blockSize);
	image.set(commit, pair[0] * config.blockSize);
}
function writeCtzFile(image, content, alloc, blockSize) {
	const size = content.length;
	const diskBlocks = [];
	let remaining = size;
	let contentOff = 0;
	let ctzIdx = 0;
	while (remaining > 0) {
		const diskBlock = alloc.alloc();
		diskBlocks.push(diskBlock);
		const nPointers = ctzPointerCount(ctzIdx);
		const capacity = blockSize - 4 * nPointers;
		const base = diskBlock * blockSize;
		let ptrOff = 0;
		for (let i = 0; i < nPointers; i++) {
			const target = diskBlocks[ctzIdx - (1 << i)];
			writeU32le(image, base + ptrOff, target);
			ptrOff += 4;
		}
		const toWrite = Math.min(remaining, capacity);
		image.set(content.subarray(contentOff, contentOff + toWrite), base + ptrOff);
		contentOff += toWrite;
		remaining -= toWrite;
		ctzIdx++;
	}
	return {
		head: diskBlocks[diskBlocks.length - 1],
		size
	};
}
function buildDirEntries(entries, image, alloc, config, isSuperblock) {
	const meta = [];
	let nextId = 0;
	if (isSuperblock) {
		meta.push(...buildSuperblockEntries(config));
		nextId = 1;
	}
	const sorted = [...entries].sort((a, b) => a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
	for (const entry of sorted) {
		const id = nextId++;
		const nameBytes = new TextEncoder().encode(entry.name);
		if (nameBytes.length > config.nameMax) throw new Error(`littlefs: file name '${entry.name}' exceeds name_max (${config.nameMax})`);
		if (entry.isDir) {
			meta.push({
				type3: 2,
				id,
				data: nameBytes
			});
			const dirStruct = new Uint8Array(8);
			writeU32le(dirStruct, 0, entry.dirPair[0]);
			writeU32le(dirStruct, 4, entry.dirPair[1]);
			meta.push({
				type3: 512,
				id,
				data: dirStruct
			});
		} else {
			meta.push({
				type3: 1,
				id,
				data: nameBytes
			});
			const content = entry.content;
			if (content.length <= config.inlineMax) meta.push({
				type3: 513,
				id,
				data: content
			});
			else {
				const ctz = writeCtzFile(image, content, alloc, config.blockSize);
				const ctzData = new Uint8Array(8);
				writeU32le(ctzData, 0, ctz.head);
				writeU32le(ctzData, 4, ctz.size);
				meta.push({
					type3: 514,
					id,
					data: ctzData
				});
			}
		}
	}
	return meta;
}
function processDirectory(dir, image, alloc, config) {
	const pair = alloc.allocPair();
	const dirEntries = [];
	for (const child of dir.children) if (child.kind === "file") dirEntries.push({
		name: child.name,
		isDir: false,
		content: child.content
	});
	else {
		const childPair = processDirectory(child, image, alloc, config);
		dirEntries.push({
			name: child.name,
			isDir: true,
			dirPair: childPair
		});
	}
	const { meta } = splitEntries(dirEntries, image, alloc, config, false);
	writeMetaPair(image, pair, 1, meta, config);
	return pair;
}
function estimateCommitSize(entries, progSize) {
	let size = 4;
	for (const e of entries) size += 4 + e.data.length;
	size += 8;
	const padding = progSize > 1 ? (progSize - size % progSize) % progSize : 0;
	return size + padding;
}
function splitEntries(entries, image, alloc, config, isSuperblock) {
	const meta = buildDirEntries(entries, image, alloc, config, isSuperblock);
	const commitSize = estimateCommitSize(meta, config.progSize);
	if (commitSize <= config.blockSize) return {
		meta,
		tailPair: null
	};
	const sorted = [...entries].sort((a, b) => a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
	if (sorted.length <= 1) {
		const name = sorted.length === 1 ? sorted[0].name : "(superblock)";
		throw new Error(`littlefs: single directory entry '${name}' exceeds metadata block capacity (need ${commitSize} bytes, block size is ${config.blockSize})`);
	}
	const splitPoint = Math.max(1, Math.floor(sorted.length / 2));
	const firstHalf = sorted.slice(0, splitPoint);
	const secondHalf = sorted.slice(splitPoint);
	const tailPair = alloc.allocPair();
	const { meta: tailMeta } = splitEntries(secondHalf, image, alloc, config, false);
	writeMetaPair(image, tailPair, 1, tailMeta, config);
	let firstMeta = buildDirEntries(firstHalf, image, alloc, config, isSuperblock);
	const tailData = new Uint8Array(8);
	writeU32le(tailData, 0, tailPair[0]);
	writeU32le(tailData, 4, tailPair[1]);
	firstMeta.push({
		type3: LFS_TYPE_HARDTAIL,
		id: 1023,
		data: tailData
	});
	const firstCommitSize = estimateCommitSize(firstMeta, config.progSize);
	if (firstCommitSize > config.blockSize) {
		if (firstHalf.length <= 1) {
			const name = firstHalf.length === 1 ? firstHalf[0].name : "(superblock)";
			throw new Error(`littlefs: single directory entry '${name}' exceeds metadata block capacity (need ${firstCommitSize} bytes, block size is ${config.blockSize})`);
		}
		const sp2 = Math.max(1, Math.floor(firstHalf.length / 2));
		const firstFirst = firstHalf.slice(0, sp2);
		const firstSecond = firstHalf.slice(sp2);
		const midPair = alloc.allocPair();
		const midMeta = buildDirEntries(firstSecond, image, alloc, config, false);
		const midTailData = new Uint8Array(8);
		writeU32le(midTailData, 0, tailPair[0]);
		writeU32le(midTailData, 4, tailPair[1]);
		midMeta.push({
			type3: LFS_TYPE_HARDTAIL,
			id: 1023,
			data: midTailData
		});
		writeMetaPair(image, midPair, 1, midMeta, config);
		firstMeta = buildDirEntries(firstFirst, image, alloc, config, isSuperblock);
		const newTailData = new Uint8Array(8);
		writeU32le(newTailData, 0, midPair[0]);
		writeU32le(newTailData, 4, midPair[1]);
		firstMeta.push({
			type3: LFS_TYPE_HARDTAIL,
			id: 1023,
			data: newTailData
		});
	}
	return {
		meta: firstMeta,
		tailPair
	};
}
/**
* Generate a littlefs filesystem image from a virtual directory tree.
*
* Produces a binary image compatible with littlefs v2 (on-disk version 2.1).
* The image can be flashed directly to an ESP32 littlefs partition.
*/
function generate(opts) {
	const config = buildConfig(opts);
	const image = new Uint8Array(opts.imageSize).fill(255);
	const alloc = new BlockAllocator(config.blockCount, 2);
	const rootEntries = [];
	for (const child of opts.source.children) if (child.kind === "file") rootEntries.push({
		name: child.name,
		isDir: false,
		content: child.content
	});
	else {
		const childPair = processDirectory(child, image, alloc, config);
		rootEntries.push({
			name: child.name,
			isDir: true,
			dirPair: childPair
		});
	}
	const { meta, tailPair } = splitEntries(rootEntries, image, alloc, config, true);
	const superblockHeadPair = [0, 1];
	if (tailPair === null) {
		writeMetaPair(image, superblockHeadPair, 1, meta, config);
		return image;
	}
	const activeRootPair = alloc.allocPair();
	writeMetaPair(image, activeRootPair, 1, meta, config);
	const headMeta = buildSuperblockEntries(config);
	const softTailData = new Uint8Array(8);
	writeU32le(softTailData, 0, activeRootPair[0]);
	writeU32le(softTailData, 4, activeRootPair[1]);
	headMeta.push({
		type3: LFS_TYPE_SOFTTAIL,
		id: 1023,
		data: softTailData
	});
	writeMetaPair(image, superblockHeadPair, 1, headMeta, config);
	return image;
}
//#endregion
//#region src/littlefs/parser.ts
const utf8Decoder = new TextDecoder();
const utf8DecoderFatal = new TextDecoder("utf-8", { fatal: true });
function decodeEntryName(data, state, context) {
	let decoded;
	try {
		decoded = utf8DecoderFatal.decode(data);
	} catch {
		decoded = utf8Decoder.decode(data);
		emitWarning(state, formatWarning("LittleFS", context, "contains invalid UTF-8 bytes and was decoded with replacement characters"));
		return decoded;
	}
	if (data.some((byte) => byte > 127)) emitWarning(state, formatWarning("LittleFS", context, "contains non-ASCII bytes and was decoded as UTF-8"));
	return decoded;
}
function hasSuperblockEntry(entries) {
	return entries.some((entry) => entry.type3 === 255 && entry.id === 0);
}
function isCommitCrcTag(tag) {
	return (tagType3(tag) & -2) === LFS_TYPE_CCRC;
}
function readForwardCrcInfo(data) {
	if (data.length !== 8) return null;
	return {
		size: readU32le(data, 0),
		crc: readU32le(data, 4)
	};
}
function canFollowCommit(image, base, nextOff, fcrc, config, warningSink) {
	if (nextOff >= config.blockSize) return false;
	if (fcrc === null) return true;
	if (fcrc.size === 0 || nextOff + fcrc.size > config.blockSize) {
		emitWarning(warningSink, formatWarning("LittleFS", `metadata block ${base / config.blockSize}`, `stopped commit scan because FCRC size ${fcrc.size} is invalid`));
		return false;
	}
	if (lfsCrc32(image.subarray(base + nextOff, base + nextOff + fcrc.size)) !== fcrc.crc) {
		emitWarning(warningSink, formatWarning("LittleFS", `metadata block ${base / config.blockSize}`, "stopped commit scan because the next commit failed FCRC validation"));
		return false;
	}
	return true;
}
function readMetaPair(image, pair, config, warningSink) {
	let bestBlock = -1;
	let bestRev = 0;
	for (let i = 0; i < 2; i++) {
		const blockAddr = pair[i];
		if (blockAddr >= config.blockCount) continue;
		const base = blockAddr * config.blockSize;
		const rev = readU32le(image, base);
		if (validateBlock(image, base, rev, config) !== null) {
			if (bestBlock < 0 || seqCmp(rev, bestRev) > 0) {
				bestBlock = i;
				bestRev = rev;
			}
		}
	}
	if (bestBlock < 0) throw new ParseError(`littlefs: corrupt metadata pair [${pair[0]}, ${pair[1]}] - no valid commits found`);
	return parseBlock(image, pair[bestBlock] * config.blockSize, config, warningSink);
}
/** Sequence comparison for revision counts (handles wrap-around). */
function seqCmp(a, b) {
	const diff = a - b | 0;
	if (diff > 0) return 1;
	if (diff < 0) return -1;
	return 0;
}
/**
* Validate a metadata block by scanning all commits and checking CRCs.
* Returns the end offset of the last valid commit, or null if no valid commit.
*/
function validateBlock(image, base, _rev, config) {
	let off = 0;
	let ptag = 4294967295;
	let crc = lfsCrc32(image.subarray(base, base + 4));
	off = 4;
	let lastValidOff = null;
	let commitFcrc = null;
	while (off < config.blockSize) {
		if (off + 4 > config.blockSize) break;
		const rawTag = readU32be(image, base + off);
		crc = lfsCrc32(image.subarray(base + off, base + off + 4), crc);
		const tag = (rawTag ^ ptag) >>> 0;
		if (!tagIsValid(tag)) break;
		if (off + tagDsize(tag) > config.blockSize) break;
		ptag = tag;
		if (isCommitCrcTag(tag)) {
			if (tagSize(tag) < 4) break;
			const storedCrc = readU32le(image, base + off + 4);
			if (crc !== storedCrc) break;
			lastValidOff = off + tagDsize(tag);
			if (!canFollowCommit(image, base, lastValidOff, commitFcrc, config)) break;
			ptag ^= (tagChunk(tag) & 1) << 31 >>> 0;
			ptag = ptag >>> 0;
			crc = 4294967295;
			commitFcrc = null;
		} else {
			const dataLen = tagSize(tag);
			if (dataLen > 0) crc = lfsCrc32(image.subarray(base + off + 4, base + off + 4 + dataLen), crc);
			if (tagType3(tag) === 1535) commitFcrc = readForwardCrcInfo(image.subarray(base + off + 4, base + off + 4 + dataLen));
		}
		off += tagDsize(tag);
	}
	return lastValidOff;
}
/** Parse all valid commits in a metadata block and collect entries. */
function parseBlock(image, base, config, warningSink) {
	let off = 4;
	let ptag = 4294967295;
	let crc = lfsCrc32(image.subarray(base, base + 4));
	let count = 0;
	let tail = [LFS_BLOCK_NULL, LFS_BLOCK_NULL];
	let tailType = null;
	const entriesMap = /* @__PURE__ */ new Map();
	let tempCount = 0;
	let tempTail = [LFS_BLOCK_NULL, LFS_BLOCK_NULL];
	let tempTailType = null;
	const tempEntries = /* @__PURE__ */ new Map();
	let commitFcrc = null;
	while (off < config.blockSize) {
		if (off + 4 > config.blockSize) break;
		const rawTag = readU32be(image, base + off);
		crc = lfsCrc32(image.subarray(base + off, base + off + 4), crc);
		const tag = (rawTag ^ ptag) >>> 0;
		if (!tagIsValid(tag)) break;
		if (off + tagDsize(tag) > config.blockSize) break;
		ptag = tag;
		if (isCommitCrcTag(tag)) {
			if (tagSize(tag) < 4) break;
			const storedCrc = readU32le(image, base + off + 4);
			if (crc !== storedCrc) break;
			count = tempCount;
			tail = [...tempTail];
			tailType = tempTailType;
			for (const [key, entry] of tempEntries) entriesMap.set(key, entry);
			if (!canFollowCommit(image, base, off + tagDsize(tag), commitFcrc, config, warningSink)) break;
			ptag ^= (tagChunk(tag) & 1) << 31 >>> 0;
			ptag = ptag >>> 0;
			crc = 4294967295;
			commitFcrc = null;
		} else {
			const t3 = tagType3(tag);
			const id = tagId(tag);
			const sz = tagSize(tag);
			if (sz > 0) crc = lfsCrc32(image.subarray(base + off + 4, base + off + 4 + sz), crc);
			const data = sz > 0 ? image.slice(base + off + 4, base + off + 4 + sz) : new Uint8Array(0);
			if (tagType1(tag) === 0) {
				if (id >= tempCount) tempCount = id + 1;
			} else if (tagType1(tag) === 4) {
				if (t3 === 1025) {
					if (id >= tempCount) tempCount = id + 1;
				} else if (t3 === 1279) {
					tempCount--;
					const toRemove = [];
					const toShift = [];
					for (const [key, entry] of tempEntries) if (entry.id === id) toRemove.push(key);
					else if (entry.id > id) {
						toRemove.push(key);
						toShift.push([key, {
							...entry,
							id: entry.id - 1
						}]);
					}
					for (const k of toRemove) tempEntries.delete(k);
					for (const [_k, entry] of toShift) {
						const newKey = `${entry.type3}:${entry.id}`;
						tempEntries.set(newKey, entry);
					}
				}
			} else if (tagType1(tag) === 6) {
				if (data.length !== 8) throw new ParseError(`littlefs: invalid tail tag size ${data.length}`);
				const nextTailType = t3;
				if (nextTailType !== 1536 && nextTailType !== 1537) throw new ParseError(`littlefs: unsupported tail tag type 0x${nextTailType.toString(16)}`);
				tempTail = [readU32le(data, 0), readU32le(data, 4)];
				tempTailType = nextTailType;
			} else if (tagType1(tag) === 7) {
				if (t3 !== 2047) throw new ParseError(`littlefs: unsupported global-state tag type 0x${t3.toString(16)}`);
				if (data.length !== 12) throw new ParseError(`littlefs: invalid move-state tag size ${data.length}`);
			}
			if (t3 === 1535) {
				const fcrc = readForwardCrcInfo(data);
				if (fcrc === null) throw new ParseError(`littlefs: invalid FCRC tag size ${data.length}`);
				commitFcrc = fcrc;
			}
			const key = `${t3}:${id}`;
			tempEntries.set(key, {
				type3: t3,
				id,
				size: sz,
				data
			});
		}
		off += tagDsize(tag);
	}
	return {
		entries: [...entriesMap.values()],
		count,
		tail,
		tailType
	};
}
function assertValidBlock(block, config, context) {
	if (!Number.isInteger(block) || block < 0 || block >= config.blockCount) throw new ParseError(`littlefs: ${context} points to invalid block ${block} (expected 0..${config.blockCount - 1})`);
}
function assertDataBlock(block, config, context) {
	assertValidBlock(block, config, context);
	if (block === 0 || block === 1) throw new ParseError(`littlefs: ${context} points to reserved superblock block ${block}`);
}
function readCtzFile(image, head, fileSize, config) {
	if (fileSize === 0) return new Uint8Array(0);
	if (fileSize < 0 || fileSize > config.fileMax) throw new ParseError(`littlefs: invalid CTZ file size ${fileSize} (max ${config.fileMax})`);
	let remaining = fileSize;
	let idx = 0;
	while (remaining > 0) {
		const cap = ctzBlockDataSize(idx, config.blockSize);
		remaining -= Math.min(remaining, cap);
		idx++;
	}
	const totalBlocks = idx;
	const blockMap = Array.from({ length: totalBlocks });
	blockMap[totalBlocks - 1] = head;
	assertDataBlock(head, config, "CTZ head");
	for (let i = totalBlocks - 1; i > 0; i--) {
		const current = blockMap[i];
		assertDataBlock(current, config, `CTZ block ${i}`);
		const prev = readU32le(image, current * config.blockSize);
		assertDataBlock(prev, config, `CTZ block ${i} predecessor`);
		blockMap[i - 1] = prev;
	}
	const result = new Uint8Array(fileSize);
	let written = 0;
	remaining = fileSize;
	for (let i = 0; i < totalBlocks && remaining > 0; i++) {
		const block = blockMap[i];
		assertDataBlock(block, config, `CTZ data block ${i}`);
		const base = block * config.blockSize;
		const dataOff = 4 * ctzPointerCount(i);
		const capacity = config.blockSize - dataOff;
		const toRead = Math.min(remaining, capacity);
		result.set(image.subarray(base + dataOff, base + dataOff + toRead), written);
		written += toRead;
		remaining -= toRead;
	}
	return result;
}
function extractFiles(entries, image, config, state) {
	const nameMap = /* @__PURE__ */ new Map();
	const structMap = /* @__PURE__ */ new Map();
	for (const entry of entries) {
		const t1 = entry.type3 >>> 8 & 7;
		if (t1 === 0 && entry.type3 !== 255) {
			const name = decodeEntryName(entry.data, state, `directory entry id ${entry.id} name in metadata tag 0x${entry.type3.toString(16)}`);
			nameMap.set(entry.id, {
				name,
				type: entry.type3 & 255
			});
		} else if (t1 === 2) structMap.set(entry.id, entry);
	}
	const files = [];
	for (const [id, info] of nameMap) {
		if (info.type !== 1 && info.type !== 2) {
			emitWarning(state, formatWarning("LittleFS", `entry '${info.name}'`, `skipped because file type 0x${info.type.toString(16)} is unsupported`));
			continue;
		}
		const structEntry = structMap.get(id);
		const fi = {
			id,
			name: info.name,
			type: info.type
		};
		if (info.type === 2) {
			if (!structEntry || structEntry.type3 !== 512) throw new ParseError(`littlefs: directory '${info.name}' is missing a dir-struct tag`);
			if (structEntry.data.length !== 8) throw new ParseError(`littlefs: directory '${info.name}' has invalid dir-struct size ${structEntry.data.length}`);
			fi.dirPair = [readU32le(structEntry.data, 0), readU32le(structEntry.data, 4)];
			assertDataBlock(fi.dirPair[0], config, `directory '${info.name}' pair[0]`);
			assertDataBlock(fi.dirPair[1], config, `directory '${info.name}' pair[1]`);
		} else if (info.type === 1) {
			if (!structEntry) throw new ParseError(`littlefs: file '${info.name}' is missing a struct tag`);
			if (structEntry.type3 === 513) fi.content = structEntry.data;
			else if (structEntry.type3 === 514) {
				if (structEntry.data.length !== 8) throw new ParseError(`littlefs: file '${info.name}' has invalid CTZ struct size ${structEntry.data.length}`);
				fi.content = readCtzFile(image, readU32le(structEntry.data, 0), readU32le(structEntry.data, 4), config);
			} else throw new ParseError(`littlefs: file '${info.name}' uses unsupported struct type 0x${structEntry.type3.toString(16)}`);
		}
		files.push(fi);
	}
	return files.sort((a, b) => a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
}
function accumulateMoveState(entries, state) {
	for (const entry of entries) {
		if (entry.type3 !== 2047) continue;
		for (let i = 0; i < state.moveStateXor.length; i++) state.moveStateXor[i] = (state.moveStateXor[i] ?? 0) ^ (entry.data[i] ?? 0);
	}
}
function assertMoveStateClear(state) {
	for (const value of state.moveStateXor) if (value !== 0) throw new ParseError("littlefs: filesystem has an active move/sync global state; refusing to parse potentially inconsistent data");
}
function readDirectory(image, pair, config, prefix, result, parentDir, state) {
	const directoryKey = `${pair[0]}:${pair[1]}`;
	if (state.activeDirectories.has(directoryKey)) throw new ParseError(`littlefs: detected directory cycle at metadata pair [${pair[0]}, ${pair[1]}]`);
	state.activeDirectories.add(directoryKey);
	let currentPair = pair;
	const seenPairs = /* @__PURE__ */ new Set();
	try {
		while (true) {
			const pairKey = `${currentPair[0]}:${currentPair[1]}`;
			if (seenPairs.has(pairKey)) throw new ParseError(`littlefs: detected hard-tail cycle at metadata pair [${currentPair[0]}, ${currentPair[1]}]`);
			seenPairs.add(pairKey);
			const meta = readMetaPair(image, currentPair, config, state);
			accumulateMoveState(meta.entries, state);
			const files = extractFiles(meta.entries, image, config, state);
			for (const fi of files) {
				const fullPath = prefix + fi.name;
				if (fi.type === 2 && fi.dirPair) {
					const subDir = createDir(fi.name);
					parentDir.children.push(subDir);
					readDirectory(image, fi.dirPair, config, fullPath + "/", result, subDir, state);
				} else if (fi.type === 1) {
					const content = fi.content ?? new Uint8Array(0);
					result.push({
						path: fullPath,
						size: content.length,
						content
					});
					parentDir.children.push(createFile(fi.name, content));
				}
			}
			if (meta.tailType === 1537 && meta.tail[0] !== 4294967295 && meta.tail[1] !== 4294967295) currentPair = meta.tail;
			else break;
		}
	} finally {
		state.activeDirectories.delete(directoryKey);
	}
}
function resolveRootPair(image, initialPair, config, warningSink) {
	let currentPair = initialPair;
	const seen = /* @__PURE__ */ new Set();
	while (true) {
		const key = `${currentPair[0]}:${currentPair[1]}`;
		if (seen.has(key)) throw new ParseError(`littlefs: detected superblock soft-tail cycle at [${key.replace(":", ", ")}]`);
		seen.add(key);
		const meta = readMetaPair(image, currentPair, config, warningSink);
		if (meta.tailType !== 1536) return currentPair;
		if (meta.tail[0] === 4294967295 || meta.tail[1] === 4294967295) throw new ParseError("littlefs: superblock soft-tail points to a null metadata pair");
		assertValidBlock(meta.tail[0], config, "superblock soft-tail");
		assertValidBlock(meta.tail[1], config, "superblock soft-tail");
		if (!hasSuperblockEntry(readMetaPair(image, meta.tail, config, warningSink).entries)) return currentPair;
		currentPair = meta.tail;
	}
}
function readSuperblock(entries) {
	let magic = null;
	let sbData = null;
	for (const entry of entries) {
		if (entry.type3 === 255 && entry.id === 0) magic = entry.data;
		if (entry.type3 === 513 && entry.id === 0) sbData = entry.data;
	}
	if (!magic || new TextDecoder().decode(magic) !== "littlefs") throw new ParseError("littlefs: invalid superblock magic");
	if (!sbData || sbData.length < 24) throw new ParseError("littlefs: superblock data too short");
	const version = readU32le(sbData, 0);
	const majorVersion = version >>> 16 & 65535;
	if (majorVersion !== 2) throw new ParseError(`littlefs: unsupported version ${majorVersion}.${version & 65535}, expected 2.x`);
	return {
		version,
		blockSize: readU32le(sbData, 4),
		blockCount: readU32le(sbData, 8),
		nameMax: readU32le(sbData, 12),
		fileMax: readU32le(sbData, 16),
		attrMax: readU32le(sbData, 20)
	};
}
/**
* Parse a littlefs v2 filesystem image and extract all files.
*
* Supports inline files, CTZ skip-list files, nested directories,
* and multi-commit metadata blocks.
*/
function parse(image, opts = {}) {
	const state = {
		activeDirectories: /* @__PURE__ */ new Set(),
		moveStateXor: new Uint8Array(12),
		warnings: [],
		onWarning: opts.onWarning
	};
	const blockSize = opts.blockSize ?? 4096;
	const rootMeta = readMetaPair(image, [0, 1], buildConfig({
		imageSize: image.length,
		blockSize,
		readSize: opts.readSize,
		progSize: opts.progSize,
		nameMax: opts.nameMax,
		fileMax: opts.fileMax,
		attrMax: opts.attrMax
	}), state);
	const superblock = readSuperblock(rootMeta.entries);
	const config = buildConfig({
		imageSize: image.length,
		blockSize: superblock.blockSize,
		readSize: opts.readSize ?? 16,
		progSize: opts.progSize ?? 16,
		nameMax: superblock.nameMax,
		fileMax: superblock.fileMax,
		attrMax: superblock.attrMax
	});
	if (config.blockCount < superblock.blockCount) throw new ParseError(`littlefs: image too small - superblock claims ${superblock.blockCount} blocks but image only has ${config.blockCount} blocks`);
	const rootPair = resolveRootPair(image, [0, 1], config, state);
	const meta = rootPair[0] === 0 && rootPair[1] === 1 && superblock.blockSize === blockSize ? rootMeta : readMetaPair(image, rootPair, config, state);
	const files = [];
	const root = createDir("/");
	accumulateMoveState(rootMeta.entries, state);
	if (!(rootPair[0] === 0 && rootPair[1] === 1 && superblock.blockSize === blockSize)) accumulateMoveState(meta.entries, state);
	const dirFiles = extractFiles(meta.entries, image, config, state);
	for (const fi of dirFiles) if (fi.type === 2 && fi.dirPair) {
		const subDir = createDir(fi.name);
		root.children.push(subDir);
		readDirectory(image, fi.dirPair, config, "/" + fi.name + "/", files, subDir, state);
	} else if (fi.type === 1) {
		const content = fi.content ?? new Uint8Array(0);
		files.push({
			path: "/" + fi.name,
			size: content.length,
			content
		});
		root.children.push(createFile(fi.name, content));
	}
	if (meta.tailType === 1537 && meta.tail[0] !== 4294967295 && meta.tail[1] !== 4294967295) readDirectory(image, meta.tail, config, "/", files, root, state);
	assertMoveStateClear(state);
	files.sort((a, b) => a.path < b.path ? -1 : a.path > b.path ? 1 : 0);
	return {
		config,
		superblock,
		files,
		root,
		warnings: state.warnings
	};
}
//#endregion
//#region src/littlefs/index.ts
var littlefs_exports = /* @__PURE__ */ __exportAll({
	buildConfig: () => buildConfig,
	generate: () => generate,
	parse: () => parse
});
//#endregion
export { buildConfig as i, parse as n, generate as r, littlefs_exports as t };

//# sourceMappingURL=littlefs-BR7-7x3D.mjs.map