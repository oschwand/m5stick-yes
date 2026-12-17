//#region src/common/errors.ts
var EspPartitionsError = class extends Error {
	constructor(message) {
		super(message);
		this.name = "EspPartitionsError";
	}
};
var ValidationError = class extends EspPartitionsError {
	constructor(message) {
		super(message);
		this.name = "ValidationError";
	}
};
var ParseError = class extends EspPartitionsError {
	constructor(message) {
		super(message);
		this.name = "ParseError";
	}
};
var InputError = class extends EspPartitionsError {
	constructor(message) {
		super(message);
		this.name = "InputError";
	}
};
var NotAlignedError = class extends EspPartitionsError {
	constructor(message) {
		super(message);
		this.name = "NotAlignedError";
	}
};
//#endregion
//#region src/common/diagnostics.ts
function createWarningSink(onWarning) {
	return {
		warnings: [],
		onWarning
	};
}
function emitWarning(sink, warning) {
	if (!sink) return;
	if (sink.warnings.some((item) => item.fs === warning.fs && item.subject === warning.subject && item.reason === warning.reason)) return;
	sink.warnings.push(warning);
	sink.onWarning?.(warning);
}
function formatWarning(fs, subject, reason) {
	return {
		fs,
		subject,
		reason,
		message: `${fs}: ${subject}; ${reason}`
	};
}
//#endregion
export { InputError as a, ValidationError as c, EspPartitionsError as i, emitWarning as n, NotAlignedError as o, formatWarning as r, ParseError as s, createWarningSink as t };

//# sourceMappingURL=diagnostics-0UJb7T5a.mjs.map