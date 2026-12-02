(() => {
	const tokens = document.querySelectorAll("[data-hint]");
	if (!tokens.length) return;

	const tip = document.createElement("div");
	tip.id = "hint-tip";
	tip.setAttribute("role", "tooltip");
	tip.setAttribute("aria-hidden", "true");
	const head = document.createElement("span");
	head.className = "hint-tok";
	const body = document.createElement("span");
	tip.append(head, body);
	document.body.append(tip);

	let active = null;

	const hide = () => {
		if (active) {
			active.removeAttribute("data-hint-open");
			active = null;
		}
		tip.classList.remove("visible");
		tip.setAttribute("aria-hidden", "true");
	};

	const show = (el) => {
		if (active && active !== el) active.removeAttribute("data-hint-open");
		active = el;
		el.setAttribute("data-hint-open", "");

		const label = el.dataset.hintTitle || el.textContent.trim();
		head.textContent = label;
		body.textContent = el.dataset.hint;

		tip.style.left = "0px";
		tip.style.top = "0px";
		tip.classList.add("visible");
		tip.setAttribute("aria-hidden", "false");

		const r = el.getBoundingClientRect();
		const tw = tip.offsetWidth;
		const th = tip.offsetHeight;
		const pad = 10;

		let left = r.left + r.width / 2 - tw / 2;
		left = Math.max(pad, Math.min(left, window.innerWidth - tw - pad));

		let top = r.top - th - 8;
		if (top < pad) top = r.bottom + 8;

		tip.style.left = `${Math.round(left)}px`;
		tip.style.top = `${Math.round(top)}px`;
	};

	for (const el of tokens) {
		if (!el.hasAttribute("tabindex")) el.setAttribute("tabindex", "0");
		el.removeAttribute("title");
		el.addEventListener("mouseenter", () => show(el));
		el.addEventListener("mouseleave", () => { if (active === el) hide(); });
		el.addEventListener("focus", () => show(el));
		el.addEventListener("blur", () => { if (active === el) hide(); });
		el.addEventListener("click", (e) => {
			e.stopPropagation();
			if (active === el) hide(); else show(el);
		});
	}

	document.addEventListener("click", hide);
	document.addEventListener("keydown", (e) => { if (e.key === "Escape") hide(); });
	window.addEventListener("scroll", hide, { passive: true });
	window.addEventListener("resize", hide, { passive: true });
})();
