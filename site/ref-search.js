(() => {
	const input = document.getElementById("ref-search-input");
	const results = document.getElementById("ref-search-results");
	if (!input || !results) return;

	let items = null;
	const load = async () => {
		if (items) return items;
		const res = await fetch("./search-index.json");
		items = res.ok ? await res.json() : [];
		return items;
	};

	const render = (list) => {
		results.textContent = "";
		for (const item of list.slice(0, 24)) {
			const li = document.createElement("li");
			const head = document.createElement("div");
			head.className = "res-head";
			const a = document.createElement("a");
			a.href = item.url;
			a.textContent = item.label;
			const kind = document.createElement("span");
			kind.className = "res-kind";
			kind.textContent = item.kind;
			head.append(a, kind);
			li.append(head);
			if (item.doc) {
				const p = document.createElement("p");
				p.className = "res-doc";
				p.textContent = item.doc;
				li.append(p);
			}
			results.append(li);
		}
	};

	input.addEventListener("input", async () => {
		const q = input.value.trim().toLowerCase();
		if (!q) { results.textContent = ""; return; }
		const all = await load();
		const scored = [];
		for (const item of all) {
			const name = item.name.toLowerCase();
			const label = item.label.toLowerCase();
			const hay = (label + " " + item.signature + " " + item.doc).toLowerCase();
			if (name === q) scored.push([0, item]);
			else if (name.startsWith(q)) scored.push([1, item]);
			else if (label.includes(q)) scored.push([2, item]);
			else if (hay.includes(q)) scored.push([3, item]);
		}
		scored.sort((a, b) => a[0] - b[0]);
		render(scored.map((x) => x[1]));
	});

	document.addEventListener("keydown", (e) => {
		if (e.key === "/" && document.activeElement !== input &&
			!/^(INPUT|TEXTAREA|SELECT)$/.test(document.activeElement?.tagName || "")) {
			e.preventDefault();
			input.focus();
			input.select();
		} else if (e.key === "Escape" && document.activeElement === input) {
			input.value = "";
			results.textContent = "";
			input.blur();
		}
	});
})();
