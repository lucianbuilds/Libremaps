// Starter regional download, not the whole Bay Area. Expand the bbox only if
// both endpoints and an entire connecting route fit inside the resulting pack.
// bbox order: south,west,north,east. Export RAW OSM XML, NOT GeoJSON.
[out:xml][timeout:180];
way["highway"](37.77,-122.30,37.84,-122.23)->.roads;
rel(bw.roads)["type"~"^restriction"]->.turns;
// Include original roads' nodes and their parent restriction relations, but do
// not recursively add unrelated outside member ways without THEIR restrictions.
node(w.roads)->.roadnodes;
(.roads;.roadnodes;.turns;);
out body;
