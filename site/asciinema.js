(() => {
	const containers = document.querySelectorAll(".cast-player[data-cast]");
	if (!containers.length) return;

	// High-contrast ANSI-16 terminal palette tuned for a true black CRT screen.
	const PALETTE_16 = [
		"#111315", // 0 black
		"#ff5f56", // 1 red
		"#5af78e", // 2 green
		"#f3f99d", // 3 yellow
		"#57c7ff", // 4 blue
		"#ff6ac1", // 5 magenta
		"#9aedfe", // 6 cyan
		"#e2e5ea", // 7 white
		"#686d76", // 8 bright black
		"#ff7b72", // 9 bright red
		"#7ee787", // 10 bright green
		"#f8e58c", // 11 bright yellow
		"#79c0ff", // 12 bright blue
		"#d2a8ff", // 13 bright magenta
		"#a5f3fc", // 14 bright cyan
		"#ffffff", // 15 bright white
	];

	const DEFAULT_FG = "#e8eaed";
	const DEFAULT_BG = "#000000";

	function color256(n) {
		if (n < 0 || n > 255) return null;
		if (n < 16) return PALETTE_16[n];
		if (n < 232) {
			const idx = n - 16;
			const r = Math.floor(idx / 36);
			const g = Math.floor((idx % 36) / 6);
			const b = idx % 6;
			const step = (v) => (v === 0 ? 0 : 55 + v * 40);
			return `rgb(${step(r)},${step(g)},${step(b)})`;
		}
		const gray = 8 + (n - 232) * 10;
		return `rgb(${gray},${gray},${gray})`;
	}

	// East Asian wide and fullwidth characters and most emoji take two columns, as the program that wrote them
	// counts them; a recording of a table with them stays aligned.
	const WIDE_RANGES = [
		[0x1100, 0x115f], [0x2e80, 0x303e], [0x3041, 0x33ff], [0x3400, 0x4dbf], [0x4e00, 0x9fff],
		[0xa000, 0xa4cf], [0xac00, 0xd7a3], [0xf900, 0xfaff], [0xfe30, 0xfe4f], [0xff00, 0xff60],
		[0xffe0, 0xffe6], [0x1f300, 0x1f64f], [0x1f900, 0x1f9ff], [0x20000, 0x3fffd],
	];

	function isWide(cp) {
		if (cp < 0x1100) return false;
		for (const [low, high] of WIDE_RANGES) {
			if (cp >= low && cp <= high) return true;
		}
		return false;
	}

	// `wide`: 0 for a cell of one column, 1 for the first cell of a wide character, 2 for its second cell.
	function blankCell() {
		return { ch: " ", fg: null, bg: null, flags: 0, wide: 0 };
	}

	function cloneCell(c) {
		return { ch: c.ch, fg: c.fg, bg: c.bg, flags: c.flags, wide: c.wide };
	}

	// Style bitflags.
	const F_BOLD = 1;
	const F_DIM = 2;
	const F_ITALIC = 4;
	const F_UNDERLINE = 8;
	const F_INVERSE = 16;

	// DEC special graphics (`ESC ( 0`): the line-drawing characters that a terminal shows for these letters.
	const DEC_GRAPHICS = {
		"`": "◆", a: "▒", f: "°", g: "±", j: "┘", k: "┐", l: "┌", m: "└", n: "┼", o: "⎺", p: "⎻", q: "─",
		r: "⎼", s: "⎽", t: "├", u: "┤", v: "┴", w: "┬", x: "│", y: "≤", z: "≥", "{": "π", "|": "≠", "}": "£", "~": "·",
	};

	// A terminal screen for the sequences that tmux, nvim and the compiler write: cursor moves, a scroll region, insert
	// and delete of lines and characters, erase, colors, the alternate screen and the line-drawing set. Queries, modes
	// it does not draw, and strings (OSC, DCS, APC) are read and dropped.
	class Terminal {
		constructor(cols, rows) {
			this.cols = cols;
			this.rows = rows;
			this.reset();
		}

		reset() {
			this.fg = null;
			this.bg = null;
			this.flags = 0;
			this.grid = this._makeGrid();
			this.altGrid = null;
			this.savedMain = null;
			this.row = 0;
			this.col = 0;
			this.wrapPending = false;
			this.cursorVisible = true;
			this.savedCursor = { row: 0, col: 0 };
			this.top = 0; // the scroll region, as rows
			this.bottom = this.rows - 1;
			this.graphics = false; // G0 is the DEC line-drawing set
			this.lastChar = " "; // the character that REP repeats
			this.dirty = new Uint8Array(this.rows).fill(1);
			this.parseState = 0; // 0 text, 1 after ESC, 2 CSI, 3 string, 4 ESC inside a string, 5 charset designation
			this.csiBuf = "";
			this.designation = "";
		}

		// A blank line: an erase keeps the current background, as xterm does.
		_blankLine() {
			const line = new Array(this.cols);
			for (let c = 0; c < this.cols; c++) {
				const cell = blankCell();
				cell.bg = this.bg;
				line[c] = cell;
			}
			return line;
		}

		_makeGrid() {
			const g = new Array(this.rows);
			for (let r = 0; r < this.rows; r++) g[r] = this._blankLine();
			return g;
		}

		snapshot() {
			const cloneGrid = (g) => (g ? g.map((r) => r.map(cloneCell)) : null);
			return {
				grid: cloneGrid(this.grid),
				altGrid: cloneGrid(this.altGrid),
				savedMain: this.savedMain ? { ...this.savedMain } : null,
				row: this.row,
				col: this.col,
				wrapPending: this.wrapPending,
				fg: this.fg,
				bg: this.bg,
				flags: this.flags,
				cursorVisible: this.cursorVisible,
				savedCursor: { ...this.savedCursor },
				top: this.top,
				bottom: this.bottom,
				graphics: this.graphics,
				lastChar: this.lastChar,
				parseState: this.parseState,
				csiBuf: this.csiBuf,
				designation: this.designation,
			};
		}

		restore(snap) {
			const cloneGrid = (g) => (g ? g.map((r) => r.map(cloneCell)) : null);
			this.grid = cloneGrid(snap.grid);
			this.altGrid = cloneGrid(snap.altGrid);
			this.savedMain = snap.savedMain ? { ...snap.savedMain } : null;
			this.row = snap.row;
			this.col = snap.col;
			this.wrapPending = snap.wrapPending;
			this.fg = snap.fg;
			this.bg = snap.bg;
			this.flags = snap.flags;
			this.cursorVisible = snap.cursorVisible;
			this.savedCursor = { ...snap.savedCursor };
			this.top = snap.top;
			this.bottom = snap.bottom;
			this.graphics = snap.graphics;
			this.lastChar = snap.lastChar;
			// A frame can end inside a sequence: the next frame goes on from there.
			this.parseState = snap.parseState;
			this.csiBuf = snap.csiBuf;
			this.designation = snap.designation;
			this.dirty.fill(1);
		}

		_markDirty(from, to) {
			for (let r = from; r <= to; r++) this.dirty[r] = 1;
		}

		// Scrolls the lines of the scroll region up: blank lines come in at its bottom.
		_scrollUp(count = 1) {
			const n = Math.min(count, this.bottom - this.top + 1);
			for (let i = 0; i < n; i++) {
				this.grid.splice(this.top, 1);
				this.grid.splice(this.bottom, 0, this._blankLine());
			}
			this._markDirty(this.top, this.bottom);
		}

		// Scrolls the lines of the scroll region down: blank lines come in at its top.
		_scrollDown(count = 1) {
			const n = Math.min(count, this.bottom - this.top + 1);
			for (let i = 0; i < n; i++) {
				this.grid.splice(this.bottom, 1);
				this.grid.splice(this.top, 0, this._blankLine());
			}
			this._markDirty(this.top, this.bottom);
		}

		// Line feed: the cursor goes down, and the region scrolls when the cursor is on its last line.
		_newline() {
			this.wrapPending = false;
			if (this.row === this.bottom) this._scrollUp(1);
			else if (this.row + 1 < this.rows) this.row += 1;
		}

		// Reverse index: the cursor goes up, and the region scrolls down when the cursor is on its first line.
		_reverseIndex() {
			this.wrapPending = false;
			if (this.row === this.top) this._scrollDown(1);
			else if (this.row > 0) this.row -= 1;
		}

		_putChar(ch, wide) {
			this.lastChar = ch;
			// A wide character does not split across two lines: it starts the next one.
			if (this.wrapPending || (wide && this.col + 1 >= this.cols)) {
				this.col = 0;
				this._newline();
			}
			const line = this.grid[this.row];
			this._breakWide(line, this.col);
			if (wide) this._breakWide(line, this.col + 1);
			const cell = line[this.col];
			cell.ch = ch;
			cell.fg = this.fg;
			cell.bg = this.bg;
			cell.flags = this.flags;
			cell.wide = wide ? 1 : 0;
			if (wide) {
				const tail = line[this.col + 1];
				tail.ch = "";
				tail.fg = this.fg;
				tail.bg = this.bg;
				tail.flags = this.flags;
				tail.wide = 2;
			}
			this.dirty[this.row] = 1;
			const advance = wide ? 2 : 1;
			if (this.col + advance >= this.cols) {
				this.col = this.cols - 1;
				this.wrapPending = true;
			} else {
				this.col += advance;
			}
		}

		// A write over one half of a wide character blanks its other half.
		_breakWide(line, col) {
			const cell = line[col];
			if (cell.wide === 1 && col + 1 < this.cols) {
				line[col + 1].ch = " ";
				line[col + 1].wide = 0;
			} else if (cell.wide === 2 && col > 0) {
				line[col - 1].ch = " ";
				line[col - 1].wide = 0;
			}
			cell.wide = 0;
		}

		_clearRange(row, startCol, endCol) {
			const line = this.grid[row];
			const lo = Math.max(0, startCol);
			const hi = Math.min(this.cols, endCol);
			if (lo < hi) {
				this._breakWide(line, lo);
				this._breakWide(line, hi - 1);
			}
			for (let c = lo; c < hi; c++) {
				const cell = line[c];
				cell.ch = " ";
				cell.fg = null;
				cell.bg = this.bg;
				cell.flags = 0;
				cell.wide = 0;
			}
			this.dirty[row] = 1;
		}

		// Insert or delete lines at the cursor, inside the scroll region; the cursor goes to the first column.
		_insertLines(count) {
			if (this.row < this.top || this.row > this.bottom) return;
			const n = Math.min(count, this.bottom - this.row + 1);
			for (let i = 0; i < n; i++) {
				this.grid.splice(this.bottom, 1);
				this.grid.splice(this.row, 0, this._blankLine());
			}
			this.col = 0;
			this.wrapPending = false;
			this._markDirty(this.row, this.bottom);
		}

		_deleteLines(count) {
			if (this.row < this.top || this.row > this.bottom) return;
			const n = Math.min(count, this.bottom - this.row + 1);
			for (let i = 0; i < n; i++) {
				this.grid.splice(this.row, 1);
				this.grid.splice(this.bottom, 0, this._blankLine());
			}
			this.col = 0;
			this.wrapPending = false;
			this._markDirty(this.row, this.bottom);
		}

		// Insert or delete characters at the cursor: the rest of the line moves right or left.
		_insertChars(count) {
			const line = this.grid[this.row];
			const n = Math.min(count, this.cols - this.col);
			this._breakWide(line, this.col);
			for (let i = 0; i < n; i++) {
				line.pop();
				const cell = blankCell();
				cell.bg = this.bg;
				line.splice(this.col, 0, cell);
			}
			this.wrapPending = false;
			this.dirty[this.row] = 1;
		}

		_deleteChars(count) {
			const line = this.grid[this.row];
			const n = Math.min(count, this.cols - this.col);
			this._breakWide(line, this.col);
			for (let i = 0; i < n; i++) {
				line.splice(this.col, 1);
				const cell = blankCell();
				cell.bg = this.bg;
				line.push(cell);
			}
			this.wrapPending = false;
			this.dirty[this.row] = 1;
		}

		_applySgr(raw) {
			if (!raw) {
				this.fg = null;
				this.bg = null;
				this.flags = 0;
				return;
			}
			const parts = raw.split(/[;:]/).map((s) => (s === "" ? 0 : parseInt(s, 10)));
			for (let i = 0; i < parts.length; i++) {
				const p = Number.isNaN(parts[i]) ? 0 : parts[i];
				if (p === 0) {
					this.fg = null;
					this.bg = null;
					this.flags = 0;
				} else if (p === 1) {
					this.flags |= F_BOLD;
				} else if (p === 2) {
					this.flags |= F_DIM;
				} else if (p === 3) {
					this.flags |= F_ITALIC;
				} else if (p === 4) {
					this.flags |= F_UNDERLINE;
				} else if (p === 7) {
					this.flags |= F_INVERSE;
				} else if (p === 22) {
					this.flags &= ~(F_BOLD | F_DIM);
				} else if (p === 23) {
					this.flags &= ~F_ITALIC;
				} else if (p === 24) {
					this.flags &= ~F_UNDERLINE;
				} else if (p === 27) {
					this.flags &= ~F_INVERSE;
				} else if (p >= 30 && p <= 37) {
					this.fg = PALETTE_16[p - 30];
				} else if (p === 39) {
					this.fg = null;
				} else if (p >= 40 && p <= 47) {
					this.bg = PALETTE_16[p - 40];
				} else if (p === 49) {
					this.bg = null;
				} else if (p >= 90 && p <= 97) {
					this.fg = PALETTE_16[p - 90 + 8];
				} else if (p >= 100 && p <= 107) {
					this.bg = PALETTE_16[p - 100 + 8];
				} else if (p === 38 || p === 48) {
					const isFg = p === 38;
					const mode = parts[i + 1];
					if (mode === 5 && i + 2 < parts.length) {
						const col = color256(parts[i + 2]);
						if (isFg) this.fg = col;
						else this.bg = col;
						i += 2;
					} else if (mode === 2 && i + 4 < parts.length) {
						const r = Math.max(0, Math.min(255, parts[i + 2] || 0));
						const g = Math.max(0, Math.min(255, parts[i + 3] || 0));
						const b = Math.max(0, Math.min(255, parts[i + 4] || 0));
						const col = `rgb(${r},${g},${b})`;
						if (isFg) this.fg = col;
						else this.bg = col;
						i += 4;
					}
				}
			}
		}

		_enterAltScreen() {
			if (this.altGrid) return;
			this.altGrid = this.grid;
			this.savedMain = {
				row: this.row,
				col: this.col,
				wrapPending: this.wrapPending,
				fg: this.fg,
				bg: this.bg,
				flags: this.flags,
			};
			this.grid = this._makeGrid();
			this.row = 0;
			this.col = 0;
			this.wrapPending = false;
			this.dirty.fill(1);
		}

		_leaveAltScreen() {
			if (!this.altGrid) return;
			this.grid = this.altGrid;
			this.altGrid = null;
			if (this.savedMain) {
				this.row = this.savedMain.row;
				this.col = this.savedMain.col;
				this.wrapPending = this.savedMain.wrapPending;
				this.fg = this.savedMain.fg;
				this.bg = this.savedMain.bg;
				this.flags = this.savedMain.flags;
				this.savedMain = null;
			}
			this.dirty.fill(1);
		}

		_moveTo(row, col) {
			this.row = Math.max(0, Math.min(this.rows - 1, row));
			this.col = Math.max(0, Math.min(this.cols - 1, col));
			this.wrapPending = false;
		}

		_execCsi(buf, finalCh) {
			// Queries and modes of other prefixes (`>`, `<`, `=`), and sequences with an intermediate byte (cursor
			// style, requests of modes), change nothing on screen.
			if (/^[<=>]/.test(buf) || /[ -/]/.test(buf)) return;
			const isPrivate = buf.startsWith("?");
			const body = isPrivate ? buf.slice(1) : buf;
			if (isPrivate) {
				const codes = body.split(";").map((s) => parseInt(s, 10));
				if (finalCh === "h" || finalCh === "l") {
					const on = finalCh === "h";
					for (const code of codes) {
						if (code === 25) {
							this.cursorVisible = on;
							this.dirty[this.row] = 1;
						} else if (code === 1049 || code === 1047 || code === 47) {
							if (on) this._enterAltScreen();
							else this._leaveAltScreen();
						}
					}
				}
				return;
			}

			if (finalCh === "m") {
				this._applySgr(body);
				return;
			}

			const nums = body ? body.split(";").map((s) => (s === "" ? 0 : parseInt(s, 10))) : [];
			const n0 = nums[0] || 0;
			const n1 = nums[1] || 0;
			const count = n0 || 1;

			switch (finalCh) {
				case "H":
				case "f":
					this._moveTo((n0 || 1) - 1, (n1 || 1) - 1);
					break;
				case "A": {
					const limit = this.row >= this.top ? this.top : 0;
					this._moveTo(Math.max(limit, this.row - count), this.col);
					break;
				}
				case "B": {
					const limit = this.row <= this.bottom ? this.bottom : this.rows - 1;
					this._moveTo(Math.min(limit, this.row + count), this.col);
					break;
				}
				case "C":
				case "a":
					this._moveTo(this.row, this.col + count);
					break;
				case "D":
					this._moveTo(this.row, this.col - count);
					break;
				case "E":
					this._moveTo(Math.min(this.bottom, this.row + count), 0);
					break;
				case "F":
					this._moveTo(Math.max(this.top, this.row - count), 0);
					break;
				case "G":
				case "`":
					this._moveTo(this.row, (n0 || 1) - 1);
					break;
				case "d":
					this._moveTo((n0 || 1) - 1, this.col);
					break;
				case "e":
					this._moveTo(this.row + count, this.col);
					break;
				case "J":
					if (n0 === 2) {
						for (let r = 0; r < this.rows; r++) this._clearRange(r, 0, this.cols);
					} else if (n0 === 0) {
						this._clearRange(this.row, this.col, this.cols);
						for (let r = this.row + 1; r < this.rows; r++) this._clearRange(r, 0, this.cols);
					} else if (n0 === 1) {
						for (let r = 0; r < this.row; r++) this._clearRange(r, 0, this.cols);
						this._clearRange(this.row, 0, this.col + 1);
					}
					// 3 erases the scrollback, which this screen does not keep.
					break;
				case "K":
					if (n0 === 0) this._clearRange(this.row, this.col, this.cols);
					else if (n0 === 1) this._clearRange(this.row, 0, this.col + 1);
					else if (n0 === 2) this._clearRange(this.row, 0, this.cols);
					break;
				case "X":
					this._clearRange(this.row, this.col, this.col + count);
					break;
				case "L":
					this._insertLines(count);
					break;
				case "M":
					this._deleteLines(count);
					break;
				case "@":
					this._insertChars(count);
					break;
				case "P":
					this._deleteChars(count);
					break;
				case "S":
					this._scrollUp(count);
					break;
				case "T":
					this._scrollDown(count);
					break;
				case "b":
					for (let i = 0; i < count; i++) this._putChar(this.lastChar, isWide(this.lastChar.codePointAt(0)));
					break;
				case "r": {
					const top = (n0 || 1) - 1;
					const bottom = (n1 || this.rows) - 1;
					if (top < bottom && bottom < this.rows) {
						this.top = top;
						this.bottom = bottom;
						this._moveTo(0, 0);
					}
					break;
				}
				case "s":
					this.savedCursor = { row: this.row, col: this.col };
					break;
				case "u":
					this._moveTo(this.savedCursor.row, this.savedCursor.col);
					break;
			}
		}

		write(text) {
			for (let i = 0; i < text.length; ) {
				const cp = text.codePointAt(i);
				const step = cp > 0xffff ? 2 : 1;
				const ch = text.slice(i, i + step);
				i += step;

				if (this.parseState === 0) {
					if (cp === 0x1b) {
						this.parseState = 1;
					} else if (cp === 0x0d) {
						this.col = 0;
						this.wrapPending = false;
					} else if (cp === 0x0a || cp === 0x0b || cp === 0x0c) {
						this._newline();
					} else if (cp === 0x08) {
						if (this.wrapPending) this.wrapPending = false;
						else if (this.col > 0) this.col -= 1;
					} else if (cp === 0x09) {
						this.wrapPending = false;
						const nextTab = (Math.floor(this.col / 8) + 1) * 8;
						this.col = Math.min(this.cols - 1, nextTab);
					} else if (cp >= 0x20 && cp !== 0x7f) {
						const shown = this.graphics && DEC_GRAPHICS[ch] ? DEC_GRAPHICS[ch] : ch;
						this._putChar(shown, isWide(shown.codePointAt(0)));
					}
				} else if (this.parseState === 1) {
					this.parseState = 0;
					if (ch === "[") {
						this.parseState = 2;
						this.csiBuf = "";
					} else if (ch === "]" || ch === "P" || ch === "_" || ch === "^" || ch === "X") {
						// OSC, DCS, APC, PM and SOS: a string up to BEL or ST, with nothing to draw.
						this.parseState = 3;
					} else if (ch === "(" || ch === ")" || ch === "*" || ch === "+") {
						this.parseState = 5;
						this.designation = ch;
					} else if (ch === "7") {
						this.savedCursor = { row: this.row, col: this.col };
					} else if (ch === "8") {
						this._moveTo(this.savedCursor.row, this.savedCursor.col);
					} else if (ch === "D") {
						this._newline();
					} else if (ch === "E") {
						this.col = 0;
						this._newline();
					} else if (ch === "M") {
						this._reverseIndex();
					} else if (ch === "c") {
						this.reset();
					}
				} else if (this.parseState === 2) {
					if (cp >= 0x40 && cp <= 0x7e) {
						this._execCsi(this.csiBuf, ch);
						this.parseState = 0;
						this.csiBuf = "";
					} else {
						this.csiBuf += ch;
					}
				} else if (this.parseState === 3) {
					if (cp === 0x07) this.parseState = 0;
					else if (cp === 0x1b) this.parseState = 4;
				} else if (this.parseState === 4) {
					this.parseState = ch === "\\" ? 0 : 3;
				} else if (this.parseState === 5) {
					// Only G0 draws here: `ESC ( 0` is the line-drawing set, `ESC ( B` is ASCII.
					if (this.designation === "(") this.graphics = ch === "0";
					this.parseState = 0;
				}
			}
		}
	}
	function formatTime(sec) {
		const clamped = Math.max(0, Math.floor(sec));
		const m = Math.floor(clamped / 60);
		const s = clamped % 60;
		return `${m}:${s < 10 ? "0" : ""}${s}`;
	}

	function parseCast(text) {
		const lines = text.split(/\r?\n/);
		let header = null;
		const frames = [];
		for (const raw of lines) {
			const line = raw.trim();
			if (!line) continue;
			const parsed = JSON.parse(line);
			if (!header) {
				header = parsed;
				continue;
			}
			if (Array.isArray(parsed) && parsed.length >= 3 && parsed[1] === "o") {
				frames.push({ t: Number(parsed[0]) || 0, data: String(parsed[2]) });
			}
		}
		if (!header || header.version !== 2) {
			throw new Error("Unsupported asciinema format");
		}
		const cols = Number(header.width) || 80;
		const rows = Number(header.height) || 24;
		const duration = frames.length ? frames[frames.length - 1].t : 0;
		return { cols, rows, duration, frames };
	}

	function styleKey(cell, isCursor) {
		return `${cell.fg || ""}|${cell.bg || ""}|${cell.flags}|${isCursor ? 1 : 0}`;
	}

	function applyCellStyle(span, cell, isCursor) {
		let fg = cell.fg;
		let bg = cell.bg;
		const flags = cell.flags;
		if (flags & F_INVERSE) {
			const tmpFg = fg || DEFAULT_FG;
			const tmpBg = bg || DEFAULT_BG;
			fg = tmpBg;
			bg = tmpFg;
		}
		if (isCursor) {
			span.className = "cast-cursor";
			return;
		}
		if (fg) span.style.color = fg;
		if (bg) span.style.backgroundColor = bg;
		if (flags & F_BOLD) span.style.fontWeight = "700";
		if (flags & F_DIM) span.style.opacity = "0.58";
		if (flags & F_ITALIC) span.style.fontStyle = "italic";
		if (flags & F_UNDERLINE) span.style.textDecoration = "underline";
	}

	function mountPlayer(root) {
		const src = root.dataset.cast;
		const screenWrap = root.querySelector(".cast-screen-wrap");
		const screenEl = root.querySelector(".cast-screen");
		const playBtn = root.querySelector('[data-cast-action="play"]');
		const restartBtn = root.querySelector('[data-cast-action="restart"]');
		const speedBtn = root.querySelector('[data-cast-action="speed"]');
		const timeEl = root.querySelector(".cast-time");
		const dimsEl = root.querySelector(".cast-dims");
		const trackEl = root.querySelector(".cast-track");
		const fillEl = root.querySelector(".cast-fill");
		const thumbEl = root.querySelector(".cast-thumb");

		if (!screenWrap || !screenEl) return;

		const reducedMotion = Boolean(
			window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches
		);

		let cast = null;
		let term = null;
		let rowEls = [];
		let snapshots = [];
		const SNAP_STEP = 80;

		let frameIdx = 0;
		let currentTime = 0;
		let playing = false;
		let userPaused = false;
		let autoStarted = false;
		let inView = false;
		let lastTick = 0;
		let rafId = 0;
		let prevCursorRow = -1;
		let prevCursorCol = -1;

		// `?t=<seconds>` opens the player at that time, paused: a link to a moment of the recording, and the check of
		// `formulatool record-demo`, which reads the screen at a time in a headless browser.
		const startParameter = new URLSearchParams(window.location.search).get("t");
		const startAt = startParameter === null ? NaN : Number(startParameter);

		const SPEEDS = [1, 1.5, 2];
		let speedIdx = 0;

		function renderDirty() {
			if (!term) return;
			const curRow = term.cursorVisible ? term.row : -1;
			const curCol = term.cursorVisible ? term.col : -1;
			if (prevCursorRow >= 0 && prevCursorRow < term.rows) term.dirty[prevCursorRow] = 1;
			if (curRow >= 0 && curRow < term.rows) term.dirty[curRow] = 1;

			for (let r = 0; r < term.rows; r++) {
				if (!term.dirty[r]) continue;
				term.dirty[r] = 0;
				const line = term.grid[r];
				const frag = document.createDocumentFragment();
				let runText = "";
				let runKey = null;
				let runCell = null;
				let runCursor = false;

				const flush = () => {
					if (!runText) return;
					if (!runCursor && !runCell.fg && !runCell.bg && runCell.flags === 0) {
						frag.appendChild(document.createTextNode(runText));
					} else {
						const span = document.createElement("span");
						applyCellStyle(span, runCell, runCursor);
						span.textContent = runText;
						frag.appendChild(span);
					}
					runText = "";
				};

				for (let c = 0; c < term.cols; c++) {
					const cell = line[c];
					if (cell.wide === 2) continue;
					const isCursor = r === curRow && c === curCol;
					if (cell.wide === 1) {
						// Its own box two columns wide: a glyph of a fallback font is not two columns of the mono font.
						flush();
						runKey = null;
						const span = document.createElement("span");
						applyCellStyle(span, cell, isCursor);
						span.classList.add("cast-wide");
						span.textContent = cell.ch;
						frag.appendChild(span);
						continue;
					}
					const key = styleKey(cell, isCursor);
					if (key !== runKey) {
						flush();
						runKey = key;
						runCell = cell;
						runCursor = isCursor;
					}
					runText += cell.ch;
				}
				flush();
				rowEls[r].replaceChildren(frag);
			}

			prevCursorRow = curRow;
			prevCursorCol = curCol;
		}

		function updateUi() {
			if (!cast) return;
			const ratio = cast.duration > 0 ? Math.max(0, Math.min(1, currentTime / cast.duration)) : 0;
			const pct = `${(ratio * 100).toFixed(2)}%`;
			if (fillEl) fillEl.style.width = pct;
			if (thumbEl) thumbEl.style.left = pct;
			if (trackEl) {
				trackEl.setAttribute("aria-valuenow", String(Math.round(currentTime)));
				trackEl.setAttribute("aria-valuetext", `${formatTime(currentTime)} of ${formatTime(cast.duration)}`);
			}
			if (timeEl) {
				timeEl.textContent = `${formatTime(currentTime)} / ${formatTime(cast.duration)}`;
			}
			if (playBtn) {
				playBtn.setAttribute("aria-pressed", String(playing));
				playBtn.setAttribute("aria-label", playing ? "Pause demo" : "Play demo");
				playBtn.setAttribute("title", playing ? "Pause" : "Play");
			}
			root.dataset.state = playing ? "playing" : "paused";
		}

		function seekTo(targetSec) {
			if (!cast || !term) return;
			const clamped = Math.max(0, Math.min(cast.duration, targetSec));
			// Find latest snapshot at or before clamped time.
			let bestSnap = null;
			for (let i = snapshots.length - 1; i >= 0; i--) {
				if (snapshots[i].t <= clamped) {
					bestSnap = snapshots[i];
					break;
				}
			}
			if (bestSnap) {
				term.restore(bestSnap.state);
				frameIdx = bestSnap.frameIdx;
			} else {
				term.reset();
				frameIdx = 0;
			}
			while (frameIdx < cast.frames.length && cast.frames[frameIdx].t <= clamped) {
				term.write(cast.frames[frameIdx].data);
				frameIdx += 1;
			}
			currentTime = clamped;
			renderDirty();
			updateUi();
		}

		function pause(byUser) {
			playing = false;
			if (byUser) userPaused = true;
			if (rafId) {
				cancelAnimationFrame(rafId);
				rafId = 0;
			}
			updateUi();
		}

		function tick(now) {
			if (!playing || !cast || !term) return;
			const dt = Math.min(0.1, Math.max(0, (now - lastTick) / 1000));
			lastTick = now;
			currentTime += dt * SPEEDS[speedIdx];
			let changed = false;
			while (frameIdx < cast.frames.length && cast.frames[frameIdx].t <= currentTime) {
				term.write(cast.frames[frameIdx].data);
				frameIdx += 1;
				changed = true;
			}
			if (changed) renderDirty();
			if (currentTime >= cast.duration) {
				currentTime = cast.duration;
				playing = false;
				rafId = 0;
				updateUi();
				return;
			}
			updateUi();
			rafId = requestAnimationFrame(tick);
		}

		function play(fromUser) {
			if (!cast || !term) return;
			if (fromUser) userPaused = false;
			if (currentTime >= cast.duration - 0.02) {
				seekTo(0);
			}
			if (playing) return;
			playing = true;
			lastTick = performance.now();
			updateUi();
			rafId = requestAnimationFrame(tick);
		}

		function togglePlay() {
			if (playing) pause(true);
			else play(true);
		}

		function fitFontSize() {
			if (!cast) return;
			const cs = window.getComputedStyle(screenWrap);
			const padX = (parseFloat(cs.paddingLeft) || 0) + (parseFloat(cs.paddingRight) || 0);
			const avail = Math.max(180, screenWrap.clientWidth - padX);
			// Paper Mono character advance is ~0.602em; keep a tiny safety margin.
			const computed = avail / (cast.cols * 0.612);
			// Below 10 px the text is hard to read: the screen scrolls sideways instead (.cast-screen).
			const px = Math.max(10, Math.min(13.4, computed));
			screenEl.style.fontSize = `${px.toFixed(2)}px`;
		}

		function buildSnapshots() {
			snapshots = [];
			const temp = new Terminal(cast.cols, cast.rows);
			for (let i = 0; i < cast.frames.length; i++) {
				if (i % SNAP_STEP === 0) {
					snapshots.push({ frameIdx: i, t: i === 0 ? 0 : cast.frames[i - 1].t, state: temp.snapshot() });
				}
				temp.write(cast.frames[i].data);
			}
		}

		function bindControls() {
			if (playBtn) playBtn.addEventListener("click", togglePlay);
			if (restartBtn) {
				restartBtn.addEventListener("click", () => {
					userPaused = false;
					seekTo(0);
					play(true);
				});
			}
			if (speedBtn) {
				speedBtn.addEventListener("click", () => {
					speedIdx = (speedIdx + 1) % SPEEDS.length;
					speedBtn.textContent = `${SPEEDS[speedIdx]}×`;
				});
			}
			screenWrap.addEventListener("click", togglePlay);
			screenWrap.addEventListener("keydown", (e) => {
				if (e.key === " " || e.key === "Enter") {
					e.preventDefault();
					togglePlay();
				}
			});

			if (trackEl) {
				let dragging = false;
				let wasPlaying = false;
				const seekFromEvent = (e) => {
					const rect = trackEl.getBoundingClientRect();
					if (rect.width <= 0) return;
					const frac = Math.max(0, Math.min(1, (e.clientX - rect.left) / rect.width));
					seekTo(frac * cast.duration);
				};
				trackEl.addEventListener("pointerdown", (e) => {
					dragging = true;
					wasPlaying = playing;
					if (playing) pause(false);
					trackEl.setPointerCapture(e.pointerId);
					seekFromEvent(e);
				});
				trackEl.addEventListener("pointermove", (e) => {
					if (dragging) seekFromEvent(e);
				});
				const finishDrag = (e) => {
					if (!dragging) return;
					dragging = false;
					try { trackEl.releasePointerCapture(e.pointerId); } catch (_) {}
					if (wasPlaying && currentTime < cast.duration - 0.02) play(false);
				};
				trackEl.addEventListener("pointerup", finishDrag);
				trackEl.addEventListener("pointercancel", finishDrag);
				trackEl.addEventListener("keydown", (e) => {
					if (e.key === "ArrowLeft") {
						e.preventDefault();
						seekTo(currentTime - 5);
					} else if (e.key === "ArrowRight") {
						e.preventDefault();
						seekTo(currentTime + 5);
					} else if (e.key === "Home") {
						e.preventDefault();
						seekTo(0);
					} else if (e.key === "End") {
						e.preventDefault();
						seekTo(cast.duration);
					}
				});
			}

			if (typeof ResizeObserver !== "undefined") {
				const ro = new ResizeObserver(fitFontSize);
				ro.observe(screenWrap);
			} else {
				window.addEventListener("resize", fitFontSize, { passive: true });
			}

			if (typeof IntersectionObserver !== "undefined") {
				const io = new IntersectionObserver(
					(entries) => {
						const entry = entries[0];
						inView = Boolean(entry && entry.isIntersecting);
						if (inView) {
							if (!reducedMotion && !userPaused) {
								if (!autoStarted) {
									autoStarted = true;
									seekTo(0);
									play(false);
								} else if (!playing && currentTime < cast.duration - 0.02) {
									play(false);
								}
							}
						} else if (playing) {
							pause(false);
						}
					},
					{ threshold: 0.35 }
				);
				io.observe(root);
			} else if (!reducedMotion) {
				autoStarted = true;
				seekTo(0);
				play(false);
			}
		}

		fetch(src)
			.then((res) => {
				if (!res.ok) throw new Error(`HTTP ${res.status}`);
				return res.text();
			})
			.then((text) => {
				cast = parseCast(text);
				term = new Terminal(cast.cols, cast.rows);
				rowEls = new Array(cast.rows);
				const frag = document.createDocumentFragment();
				for (let r = 0; r < cast.rows; r++) {
					const div = document.createElement("div");
					div.className = "cast-row";
					rowEls[r] = div;
					frag.appendChild(div);
				}
				screenEl.replaceChildren(frag);
				screenEl.style.minHeight = `calc(${cast.rows}em * var(--cast-row))`;
				if (dimsEl) {
					dimsEl.textContent = `${cast.cols}×${cast.rows}`;
				}
				if (trackEl) {
					trackEl.setAttribute("aria-valuemin", "0");
					trackEl.setAttribute("aria-valuemax", String(Math.round(cast.duration)));
				}
				buildSnapshots();
				fitFontSize();
				if (Number.isFinite(startAt)) {
					userPaused = true;
					seekTo(startAt);
				} else {
					// Render the final frame as the clean poster before autoplay or under reduced motion.
					seekTo(cast.duration);
				}
				bindControls();
			})
			.catch(() => {
				screenEl.textContent = "Demo recording unavailable.";
				root.dataset.state = "error";
			});
	}

	for (const el of containers) mountPlayer(el);
})();
