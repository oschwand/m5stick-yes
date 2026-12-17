//#region src/common/virtual-fs.ts
function createDir(name, children = []) {
	return {
		kind: "dir",
		name,
		children
	};
}
function createFile(name, content) {
	return {
		kind: "file",
		name,
		content
	};
}
/**
* Walk a directory tree in pre-order, yielding `[path, node]` pairs where
* `path` is a POSIX-style relative path (e.g. `dir/sub/file.txt`). The root
* directory itself is NOT yielded.
*/
function* walk(dir, prefix = "") {
	for (const child of dir.children) {
		const path = prefix ? `${prefix}/${child.name}` : child.name;
		yield [path, child];
		if (child.kind === "dir") yield* walk(child, path);
	}
}
function flattenFiles(dir) {
	const out = [];
	for (const [path, node] of walk(dir)) if (node.kind === "file") out.push({
		path,
		file: node
	});
	return out;
}
//#endregion
export { walk as i, createFile as n, flattenFiles as r, createDir as t };

//# sourceMappingURL=virtual-fs-U1E30oUT.mjs.map