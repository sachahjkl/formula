(() => {
	// Auto system dark/light mode with manual localStorage override.
	const themeBtn = document.getElementById("theme-toggle");
	const mediaDark = window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)");
	const currentTheme = () => {
		const saved = document.documentElement.dataset.theme;
		if (saved === "dark" || saved === "light") return saved;
		return mediaDark && mediaDark.matches ? "dark" : "light";
	};
	const syncThemeButton = () => {
		if (!themeBtn) return;
		const dark = currentTheme() === "dark";
		const next = dark ? "light" : "dark";
		themeBtn.setAttribute("aria-label", `Switch to ${next} theme`);
		themeBtn.setAttribute("title", `Switch to ${next} theme`);
		themeBtn.setAttribute("aria-pressed", String(dark));
	};
	if (themeBtn) {
		syncThemeButton();
		themeBtn.addEventListener("click", () => {
			const next = currentTheme() === "dark" ? "light" : "dark";
			document.documentElement.dataset.theme = next;
			try { localStorage.setItem("formula-theme", next); } catch (_) {}
			syncThemeButton();
		});
		if (mediaDark && mediaDark.addEventListener) {
			mediaDark.addEventListener("change", syncThemeButton);
		}
	}

	// Responsive disclosure sync for browsers without ::details-content.
	const barMenu = document.querySelector(".bar-menu");
	const outline = document.querySelector(".outline");
	if (outline) outline.open = window.innerWidth >= 1100;
	let prevWideOut = window.innerWidth >= 1100;
	window.addEventListener("resize", () => {
		const wo = window.innerWidth >= 1100;
		if (outline && wo !== prevWideOut) outline.open = wo;
		prevWideOut = wo;
	}, { passive: true });

	// The top bar keeps one row. When its links do not fit on one row, it shows the drawer menu of narrow screens
	// (.bar-compact), whatever the width; the test reads the bar itself, so a new link needs no new breakpoint. The
	// class needs ::details-content, which keeps the left tree of the documentation visible while the menu is closed;
	// elsewhere, and with no script, the bar wraps. --bar-offset is the real height of the bar, which the scroll
	// margins of the anchors and the sticky outline read.
	const bar = document.querySelector(".bar");
	const barInner = bar ? bar.querySelector(".bar-inner") : null;
	const canCompact = barInner !== null && barMenu !== null && window.CSS && CSS.supports("selector(::details-content)");
	const linksWrap = () => {
		const items = [
			barInner.querySelector(".bar-home"),
			...barInner.querySelectorAll(".bar-sections li"),
			barInner.querySelector(".search"),
			barInner.querySelector(".theme-toggle"),
		].filter((item) => item !== null);
		if (items.length === 0) return false;
		const first = items[0].getBoundingClientRect();
		const middle = first.top + first.height / 2;
		return items.some((item) => {
			const box = item.getBoundingClientRect();
			return Math.abs(box.top + box.height / 2 - middle) > box.height / 2;
		});
	};
	let barWide = null;
	const fitBar = () => {
		if (!bar) return;
		let compact = false;
		if (canCompact) {
			// Lay the links out in the row to see whether they fit; no frame is painted in between.
			bar.classList.remove("bar-compact");
			compact = window.innerWidth >= 720 && linksWrap();
			bar.classList.toggle("bar-compact", compact);
		}
		const wide = window.innerWidth >= 720 && !compact;
		if (barMenu && wide !== barWide) barMenu.open = wide;
		barWide = wide;
		document.documentElement.style.setProperty("--bar-offset", `${bar.getBoundingClientRect().height}px`);
	};
	fitBar();
	if (barInner && window.ResizeObserver) {
		// A change of height alone comes from fitBar itself; only a change of width can change the answer.
		let barWidth = -1;
		new ResizeObserver((entries) => {
			const width = entries[0].contentRect.width;
			if (width === barWidth) return;
			barWidth = width;
			fitBar();
		}).observe(barInner);
	}
	if (document.fonts) document.fonts.ready.then(fitBar);

	// Subtle scroll-spy on the right "On this page" outline.
	const outlineLinks = outline ? Array.from(outline.querySelectorAll('a[href^="#"]')) : [];
	if (outlineLinks.length > 0) {
		const targets = outlineLinks
			.map((a) => ({ a, el: document.getElementById(a.getAttribute("href").slice(1)) }))
			.filter((t) => t.el !== null);
		let current = null;
		let scheduled = false;
		const updateSpy = () => {
			scheduled = false;
			if (targets.length === 0) return;
			// A jump puts a heading at its scroll margin, which covers the bar at each width (style.css, --bar-offset);
			// the heading is current from 35 px under that place.
			const cut = (parseFloat(getComputedStyle(targets[0].el).scrollMarginTop) || 61) + 35;
			let active = targets[0];
			for (const t of targets) {
				if (t.el.getBoundingClientRect().top <= cut) active = t;
				else break;
			}
			if (active.a !== current) {
				if (current) current.removeAttribute("aria-current");
				active.a.setAttribute("aria-current", "location");
				current = active.a;
			}
		};
		const onScroll = () => {
			if (!scheduled) {
				scheduled = true;
				requestAnimationFrame(updateSpy);
			}
		};
		updateSpy();
		window.addEventListener("scroll", onScroll, { passive: true });
	}

	// Copyable "For agents" prompt on the home page.
	const copyText = async (text) => {
		if (navigator.clipboard && navigator.clipboard.writeText) {
			try {
				await navigator.clipboard.writeText(text);
				return true;
			} catch (_) {
				// Fall through to execCommand fallback.
			}
		}
		try {
			const area = document.createElement("textarea");
			area.value = text;
			area.setAttribute("readonly", "");
			area.style.position = "fixed";
			area.style.left = "-9999px";
			document.body.append(area);
			area.select();
			const ok = document.execCommand("copy");
			area.remove();
			return ok;
		} catch (_) {
			return false;
		}
	};

	for (const btn of document.querySelectorAll(".agent-copy[data-copy-target]")) {
		const label = btn.querySelector(".agent-copy-label");
		const original = label ? label.textContent : btn.textContent;
		let resetTimer = 0;
		btn.addEventListener("click", async () => {
			const target = document.getElementById(btn.dataset.copyTarget);
			if (!target) return;
			const ok = await copyText(target.textContent.trim());
			if (!ok) return;
			if (label) label.textContent = "Copied";
			else btn.textContent = "Copied";
			btn.dataset.copied = "true";
			if (resetTimer) clearTimeout(resetTimer);
			resetTimer = setTimeout(() => {
				if (label) label.textContent = original;
				else btn.textContent = original;
				delete btn.dataset.copied;
				resetTimer = 0;
			}, 1800);
		});
	}

	// Global "/" search over <root>search-index.json.
	const input = document.getElementById("site-search-input");
	const panel = document.getElementById("site-search-panel");
	const list = document.getElementById("site-search-list");
	const scriptEl = document.currentScript || document.querySelector("script[data-root]");
	const root = (scriptEl && scriptEl.dataset.root) || "./";
	if (!input || !panel || !list) return;

	let index = null;
	let selected = -1;
	let shown = [];

	const loadIndex = async () => {
		if (index) return index;
		const res = await fetch(root + "search-index.json");
		index = res.ok ? await res.json() : [];
		return index;
	};

	const closePanel = () => {
		panel.hidden = true;
		selected = -1;
		shown = [];
	};

	const updateSelection = (next) => {
		const items = list.children;
		if (selected >= 0 && selected < items.length) items[selected].removeAttribute("aria-selected");
		selected = next;
		if (selected >= 0 && selected < items.length) {
			items[selected].setAttribute("aria-selected", "true");
			items[selected].scrollIntoView({ block: "nearest" });
		}
	};

	const renderResults = (matches) => {
		list.textContent = "";
		shown = matches.slice(0, 20);
		selected = -1;
		if (shown.length === 0) {
			const p = document.createElement("p");
			p.className = "search-empty";
			p.textContent = "No matching symbols or sections.";
			list.append(p);
		} else {
			for (const item of shown) {
				const li = document.createElement("li");
				const a = document.createElement("a");
				a.href = root + item.path;
				const head = document.createElement("div");
				head.className = "search-row-head";
				const name = document.createElement("span");
				name.className = "search-name";
				name.textContent = item.label;
				const kind = document.createElement("span");
				kind.className = "search-kind";
				kind.textContent = item.kind;
				head.append(name, kind);
				a.append(head);
				if (item.doc) {
					const doc = document.createElement("p");
					doc.className = "search-doc";
					doc.textContent = item.doc;
					a.append(doc);
				}
				li.append(a);
				list.append(li);
			}
			updateSelection(0);
		}
		panel.hidden = false;
	};

	input.addEventListener("input", async () => {
		const q = input.value.trim().toLowerCase();
		if (!q) { closePanel(); return; }
		const all = await loadIndex();
		const scored = [];
		for (const item of all) {
			const name = (item.name || "").toLowerCase();
			const label = (item.label || "").toLowerCase();
			const sig = (item.signature || "").toLowerCase();
			const doc = (item.doc || "").toLowerCase();
			if (name === q) scored.push([0, name.length, item]);
			else if (name.startsWith(q)) scored.push([1, name.length, item]);
			else if (name.includes(q)) scored.push([2, name.length, item]);
			else if (label.includes(q)) scored.push([3, label.length, item]);
			else if (sig.includes(q) || doc.includes(q)) scored.push([4, label.length, item]);
		}
		scored.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
		renderResults(scored.map((x) => x[2]));
	});

	input.addEventListener("keydown", (e) => {
		if (e.key === "ArrowDown" && shown.length > 0) {
			e.preventDefault();
			updateSelection((selected + 1) % shown.length);
		} else if (e.key === "ArrowUp" && shown.length > 0) {
			e.preventDefault();
			updateSelection((selected - 1 + shown.length) % shown.length);
		} else if (e.key === "Enter" && selected >= 0 && selected < shown.length) {
			e.preventDefault();
			list.children[selected].querySelector("a").click();
		} else if (e.key === "Escape") {
			input.value = "";
			closePanel();
			input.blur();
		}
	});

	document.addEventListener("keydown", (e) => {
		if (e.key === "/" && document.activeElement !== input &&
			!/^(INPUT|TEXTAREA|SELECT)$/.test(document.activeElement?.tagName || "")) {
			e.preventDefault();
			if (barMenu && !barMenu.open) barMenu.open = true;
			input.focus();
			input.select();
		}
	});

	document.addEventListener("click", (e) => {
		const result = e.target.closest("#site-search-list a");
		if (!panel.hidden && (result || (!panel.contains(e.target) && e.target !== input))) closePanel();
		if (barMenu && barMenu.open && window.innerWidth < 720 && (result || e.target.closest(".tree a"))) {
			barMenu.open = false;
		}
	});
})();
