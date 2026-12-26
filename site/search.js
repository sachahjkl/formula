let indexPromise = null;
let latestRequest = 0;

const loadIndex = async () => {
	const response = await fetch("search-index.json");
	if (!response.ok) throw new Error("Cannot load the search index.");
	return response.json();
};

const search = (all, q) => {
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
	return scored.slice(0, 20).map((match) => match[2]);
};

self.addEventListener("message", async ({ data: { request, q } }) => {
	latestRequest = request;
	try {
		indexPromise ??= loadIndex();
		const all = await indexPromise;
		if (request === latestRequest) self.postMessage({ request, matches: search(all, q) });
	} catch (_) {
		if (request !== latestRequest) return;
		indexPromise = null;
		self.postMessage({ request, matches: null });
	}
});
