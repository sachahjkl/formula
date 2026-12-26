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

	const barMenu = document.querySelector(".bar-menu");
	const barGroups = [...document.querySelectorAll(".bar-group")];
	const outline = document.querySelector(".outline");
	if (outline) outline.open = window.innerWidth >= 1100;
	let prevWideOut = window.innerWidth >= 1100;
	window.addEventListener("resize", () => {
		const wo = window.innerWidth >= 1100;
		if (outline && wo !== prevWideOut) outline.open = wo;
		prevWideOut = wo;
	}, { passive: true });

	// Measure only the top-level items. Open groups are overlays, so their links do not affect the fit.
	const bar = document.querySelector(".bar");
	const barInner = bar ? bar.querySelector(".bar-inner") : null;
	const canCompact = barInner && barMenu && window.CSS && CSS.supports("selector(::details-content)");
	const narrowBar = window.matchMedia("(max-width: 719px)");
	const barUsesDrawer = () => narrowBar.matches || bar?.classList.contains("bar-compact");
	const linksWrap = () => {
		const items = [
			barInner.querySelector(".bar-home"),
			...barInner.querySelectorAll(".bar-sections > ul > li"),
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
		bar.classList.add("bar-enhanced");
		if (canCompact) {
			// Lay the links out in the row to see whether they fit; no frame is painted in between.
			bar.classList.remove("bar-compact");
			bar.classList.toggle("bar-compact", !narrowBar.matches && linksWrap());
		}
		const wide = !barUsesDrawer();
		if (barMenu && wide !== barWide) barMenu.open = wide;
		barWide = wide;
		updateBarOffset();
	};
	const updateBarOffset = () => {
		document.documentElement.style.setProperty("--bar-offset", `${bar.getBoundingClientRect().height}px`);
	};
	fitBar();
	if (barInner && window.ResizeObserver) {
		// A change of height alone comes from fitBar itself; only a change of width can change the answer.
		let barWidth = -1;
		new ResizeObserver((entries) => {
			const width = entries[0].contentRect.width;
			if (width === barWidth) {
				updateBarOffset();
				return;
			}
			barWidth = width;
			fitBar();
		}).observe(barInner);
	} else {
		window.addEventListener("resize", fitBar, { passive: true });
	}
	if (document.fonts) document.fonts.ready.then(fitBar);

	const closeDisclosure = (disclosure) => {
		if (!disclosure.open) return;
		const restoreFocus = disclosure.contains(document.activeElement);
		disclosure.open = false;
		if (restoreFocus) disclosure.querySelector(":scope > summary").focus();
	};

	document.addEventListener("click", (event) => {
		for (const group of barGroups) {
			if (!group.contains(event.target)) closeDisclosure(group);
		}
		if (barMenu && barUsesDrawer() && (!barMenu.contains(event.target) ||
			event.target.closest(".tree a, #site-search-list a"))) {
			closeDisclosure(barMenu);
		}
	});

	document.addEventListener("keydown", (event) => {
		if (event.key !== "Escape" || event.defaultPrevented) return;
		const openGroup = barGroups.find((group) => group.open && group.contains(event.target));
		if (openGroup) {
			closeDisclosure(openGroup);
		} else if (barMenu?.open && barUsesDrawer()) {
			closeDisclosure(barMenu);
		} else {
			for (const group of barGroups) closeDisclosure(group);
		}
	});

	// Scrolling the document as well as the sidebar can undo an anchor jump.
	const reveal = (panel, link) => {
		if (!link || panel.scrollHeight <= panel.clientHeight) return;
		const bounds = panel.getBoundingClientRect();
		const item = link.getBoundingClientRect();
		if (item.top < bounds.top || item.bottom > bounds.bottom) {
			panel.scrollTop += item.top - bounds.top - (panel.clientHeight - item.height) / 2;
		}
	};
	const tree = document.querySelector(".tree");
	const currentPage = tree?.querySelector('a[aria-current="page"]');
	const targets = outline ? [...outline.querySelectorAll('a[href^="#"]')]
		.map((a) => ({ a, el: document.getElementById(a.hash.slice(1)) }))
		.filter((target) => target.el) : [];
	const byHash = new Map(targets.map((target) => [target.a.hash, target]));
	const activeTarget = () => {
		const margin = parseFloat(getComputedStyle(targets[0].el).scrollMarginTop) || 61;
		const requested = byHash.get(location.hash);
		const bottom = window.scrollY + window.innerHeight >= document.documentElement.scrollHeight - 1;
		// Near the footer several fragment jumps can end at the same scroll position.
		if (requested) {
			const top = requested.el.getBoundingClientRect().top;
			if (Math.abs(top - margin) <= 1 || (bottom && top >= margin)) return requested;
		}
		if (bottom && window.scrollY > 0) return targets[targets.length - 1];

		let start = 0;
		let end = targets.length;
		while (start + 1 < end) {
			const middle = Math.floor((start + end) / 2);
			if (targets[middle].el.getBoundingClientRect().top <= margin + 35) start = middle;
			else end = middle;
		}
		return targets[start];
	};
	let current = null;
	let scheduled = false;
	let refresh = false;
	const updateSidebars = () => {
		scheduled = false;
		if (refresh && window.innerWidth >= 720) reveal(tree, currentPage);
		if (targets.length) {
			const active = activeTarget().a;
			if (active !== current) {
				current?.removeAttribute("aria-current");
				active.setAttribute("aria-current", "location");
				current = active;
				refresh = true;
			}
			if (refresh && window.innerWidth >= 1100) reveal(outline, current);
		}
		refresh = false;
	};
	const scheduleUpdate = (event) => {
		refresh ||= event.type !== "scroll";
		if (!scheduled) {
			scheduled = true;
			requestAnimationFrame(updateSidebars);
		}
	};
	if (currentPage || targets.length) {
		for (const event of ["pageshow", "resize", "hashchange"]) window.addEventListener(event, scheduleUpdate);
		if (targets.length) window.addEventListener("scroll", scheduleUpdate, { passive: true });
		refresh = true;
		updateSidebars();
	}

	// Keep the in-page links usable when this script is absent.
	for (const browser of document.querySelectorAll("[data-example-browser]")) {
		const tabList = browser.querySelector(".example-tabs");
		const tabs = Array.from(tabList.querySelectorAll("a"));
		const panels = tabs.map((tab) => document.getElementById(tab.hash.slice(1)));
		tabList.setAttribute("role", "tablist");

		const select = (index, focus = false) => {
			tabs.forEach((tab, current) => {
				const active = current === index;
				tab.setAttribute("aria-selected", String(active));
				tab.tabIndex = active ? 0 : -1;
				panels[current].hidden = !active;
			});
			if (focus) tabs[index].focus();
		};

		tabs.forEach((tab, index) => {
			const panel = panels[index];
			tab.setAttribute("role", "tab");
			tab.setAttribute("aria-controls", panel.id);
			panel.setAttribute("role", "tabpanel");
			panel.setAttribute("aria-labelledby", tab.id);
			tab.addEventListener("click", (event) => {
				if (event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) return;
				event.preventDefault();
				select(index, true);
			});
			tab.addEventListener("keydown", (event) => {
				if (event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) return;
				let next = index;
				switch (event.key) {
					case "ArrowLeft": next = (index + tabs.length - 1) % tabs.length; break;
					case "ArrowRight": next = (index + 1) % tabs.length; break;
					case "Home": next = 0; break;
					case "End": next = tabs.length - 1; break;
					case " ": break;
					default: return;
				}
				event.preventDefault();
				select(next, true);
			});
		});

		const selectedHash = () => tabs.findIndex((tab) => tab.hash === location.hash);
		select(Math.max(0, selectedHash()));
		window.addEventListener("hashchange", () => {
			const index = selectedHash();
			if (index >= 0) select(index);
		});
	}

	const copyText = async (text) => {
		if (navigator.clipboard && navigator.clipboard.writeText) {
			try {
				await navigator.clipboard.writeText(text);
				return true;
			} catch (_) {
				// Fall through to execCommand fallback.
			}
		}
		const active = document.activeElement;
		const area = document.createElement("textarea");
		try {
			area.value = text;
			area.setAttribute("readonly", "");
			area.style.position = "fixed";
			area.style.left = "-9999px";
			document.body.append(area);
			area.select();
			return document.execCommand("copy");
		} catch (_) {
			return false;
		} finally {
			area.remove();
			active?.focus({ preventScroll: true });
		}
	};

	for (const btn of document.querySelectorAll("[data-copy-target]")) {
		const label = btn.querySelector(".agent-copy-label");
		const status = btn.parentElement.querySelector("[role='status']");
		const original = label ? label.textContent : btn.textContent;
		const isExample = btn.classList.contains("example-copy");
		btn.hidden = false;
		let resetTimer = 0;
		btn.addEventListener("click", async () => {
			const target = document.getElementById(btn.dataset.copyTarget);
			if (!target) return;
			if (status) status.textContent = "";
			const ok = await copyText(isExample ? target.textContent : target.textContent.trim());
			if (status) status.textContent = ok ? "Code copied." : "Copy failed. Download the file instead.";
			if (!ok && !status) return;
			const feedback = ok ? "Copied" : "Copy failed";
			if (label) label.textContent = feedback;
			else btn.textContent = feedback;
			if (ok) btn.dataset.copied = "true";
			else delete btn.dataset.copied;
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
	const drawer = input.closest(".bar-menu-content");

	let worker = null;
	let request = 0;
	let pending = 0;
	let selected = -1;
	let shown = [];

	const closePanel = () => {
		pending = 0;
		panel.hidden = true;
		list.textContent = "";
		selected = -1;
		shown = [];
	};

	const revealInDrawer = (first, last = first) => {
		const top = drawer.getBoundingClientRect().top + drawer.clientTop;
		const start = first.getBoundingClientRect().top - top;
		const end = last.getBoundingClientRect().bottom - top - drawer.clientHeight;
		// If the range is taller than the drawer, keep its start visible.
		drawer.scrollTop += Math.min(start, Math.max(0, end));
	};

	const updateSelection = (next) => {
		const items = list.children;
		if (selected >= 0 && selected < items.length) items[selected].removeAttribute("aria-selected");
		selected = next;
		if (selected >= 0 && selected < items.length) {
			items[selected].setAttribute("aria-selected", "true");
			if (!panel.hidden) {
				if (drawer && barUsesDrawer()) revealInDrawer(items[selected]);
				else items[selected].scrollIntoView({ block: "nearest" });
			}
		}
	};

	const renderResults = (matches) => {
		shown = matches;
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
		if (drawer && barMenu?.open && barUsesDrawer()) {
			revealInDrawer(input, list.firstElementChild);
		}
	};

	input.addEventListener("input", () => {
		closePanel();
		const q = input.value.trim().toLowerCase();
		if (!q) return;
		if (!worker) {
			worker = new Worker(new URL("search.js", scriptEl.src));
			worker.addEventListener("message", ({ data }) => {
				if (data.request !== pending) return;
				pending = 0;
				if (data.matches) renderResults(data.matches);
				else closePanel();
			});
			worker.addEventListener("error", () => {
				worker.terminate();
				worker = null;
				closePanel();
			});
		}
		pending = ++request;
		worker.postMessage({ request, q });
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
		} else if (e.key === "Escape" && (!panel.hidden || input.value)) {
			e.preventDefault();
			input.value = "";
			closePanel();
		}
	});

	document.addEventListener("keydown", (e) => {
		if (e.key === "/" && document.activeElement !== input &&
			!/^(INPUT|TEXTAREA|SELECT)$/.test(document.activeElement?.tagName || "")) {
			e.preventDefault();
			if (barMenu && !barMenu.open) barMenu.open = true;
			if (drawer && barUsesDrawer()) {
				input.focus({ preventScroll: true });
				revealInDrawer(input, panel.hidden ? input : list.firstElementChild);
			} else {
				input.focus();
			}
			input.select();
		}
	});

	document.addEventListener("click", (e) => {
		const result = e.target.closest("#site-search-list a");
		if ((pending || !panel.hidden) && (result || (!panel.contains(e.target) && e.target !== input))) closePanel();
	});
})();
