// SPDX-License-Identifier: MIT
const $ = (id) => document.getElementById(id),
  esc = (s) =>
    String(s).replaceAll("&", "&amp;").replaceAll("<", "&lt;").replaceAll(">", "&gt;").replaceAll('"', "&quot;"),
  fmt = (n) => n.toLocaleString("en-US"),
  file = (p) => p.split("/").pop(),
  gmap = {
    継承: 0,
    内包: 1,
    単独所有: 1,
    共有保持: 2,
    参照: 2,
    要素: 2,
    型引数: 2,
    メンバー: 3,
    型指定: 4,
    呼出: 3,
    取得: 3,
    局所: 4,
    引数: 4,
    戻り値: 4,
  },
  group = ["継承", "内包・所有", "保持・参照", "呼出・取得", "型の利用"],
  colors = ["#c0a1ff", "#68d49c", "#63c3ee", "#f2b95f", "#a3b0c3"],
  enabled = group.map(() => true);

const original = parent.snapshot;
let data,
  N,
  E,
  rel,
  root,
  start,
  historyIds,
  pos,
  pair,
  scale = 1,
  tx = 0,
  ty = 0,
  bounds,
  selected,
  expand,
  lastList,
  mode;
let pageSize = 300;
function showMode(value, focus) {
  mode = value;
  $("mode").value = mode;
  data = Graph.fold(original, mode);
  N = data.nodes;
  E = data.edges;
  rel = N.map(() => []);
  for (const e of E)
  {
    rel[e[0]].push(e);
    rel[e[1]].push(e);
  }
  start = data.lookup[focus] ?? 0;
  root = start;
  historyIds = [start];
  pos = 0;
  lastList = null;
  $("unfold").hidden = mode === "type";
  $("jump").disabled = $("save").disabled = mode !== "type";
  $("search").value = "";
  $("project").value = "";
  go(start);
}
function originalId() {
  return mode === "type" ? root : N[root][6][0];
}
function symbol(e, side) {
  return original.nodes[e[8 + side] ?? e[side]][0];
}
window.selectedType = () => original.nodes[originalId()][5];
$("mode").onchange = () => showMode($("mode").value, originalId());
function jump(file, line) {
  parent.jump(file, line);
}
$("jump").onclick = () => jump(N[root][1], N[root][2]);
function hue(id) {
  return { F: "#7bddae", C: "#6eb5f5", A: "#faac62", T: "#c896ed", I: "#eece6d" }[N[id][0][0]] || "#bbb";
}
function project(id) {
  return N[id][4];
}
const key = (a, b) => a + "-" + b;
const icon = (id) =>
  '<svg viewBox="0 0 50 50"><g stroke="currentColor" stroke-width="1.8" stroke-linejoin="round"><path d="M25 3 45 14 25 25 5 14Z" fill="currentColor" fill-opacity=".52"/><path d="M5 14 25 25 25 47 5 36Z" fill="currentColor" fill-opacity=".23"/><path d="M45 14 25 25 25 47 45 36Z" fill="#161f29"/></g><path d="M15 16 34 6.5M15 19V41" fill="none" stroke="#fff4"/><text x="35" y="36" text-anchor="middle" transform="skewY(-25) translate(0 15)" font-family="Consolas" font-size="13" font-weight="bold" fill="#fff">' +
  esc(N[id][0][0]) +
  "</text></svg>";
function showList() {
  let q = $("search").value.toLowerCase().trim(),
    p = $("project").value,
    ids = [];
  for (let i = 0; i < N.length; i++)
  {
    if ((!p || p == project(i)) && (!q || (N[i][0] + " " + N[i][1]).toLowerCase().includes(q)))
    {
      ids.push(i);
    }
  }
  if (q)
  {
    ids.sort((a, b) => Number(N[b][0].toLowerCase().startsWith(q)) - Number(N[a][0].toLowerCase().startsWith(q)));
  }
  $("num").textContent = fmt(ids.length) + " / " + fmt(N.length);
  const cache = p + "|" + q;
  if (lastList !== cache)
  {
    $("list").innerHTML =
      ids
        .map(
          (i) =>
            '<button title="' +
            esc(N[i][1]) +
            ":" +
            N[i][2] +
            '" data-id="' +
            i +
            '"><span class="letter" style="--col:' +
            hue(i) +
            '">' +
            esc(N[i][0][0]) +
            '</span><span class="ell">' +
            esc(N[i][0]) +
            "</span><small>" +
            (!N[i][3] ? "宣言" : rel[i].length) +
            "</small></button>",
        )
        .join("") || '<div id="empty">一致する型がありません</div>';
    lastList = cache;
  }
  $("list").querySelector(".active")?.classList.remove("active");
  let item = $("list").querySelector('[data-id="' + root + '"]');
  if (item)
  {
    item.classList.add("active");
    if (!q)
    {
      $("list").scrollTop = Math.max(0, Math.round((item.offsetTop - $("list").clientHeight / 2) / 28) * 28);
    }
  }
}
function go(id, record = true) {
  if (id == null || !N[id])
  {
    return;
  }
  if (record && id !== root)
  {
    historyIds.splice(++pos);
    historyIds.push(id);
  }
  root = id;
  pageSize = 300;
  pair = null;
  expand = [0, 0];
  selected = "";
  showList();
  render();
}
function back(dir) {
  if (historyIds[pos + dir] != null)
  {
    go(historyIds[(pos += dir)], false);
  }
}
function links(id, side) {
  const dic = new Map();
  for (const e of rel[id])
  {
    if (e[side] === id && enabled[gmap[e[2]]])
    {
      const other = e[1 - side];
      if (!dic.has(other))
      {
        dic.set(other, []);
      }
      dic.get(other).push(e);
    }
  }
  return Array.from(dic, ([i, es]) => ({ i, es, kind: es.reduce((m, e) => Math.min(m, gmap[e[2]]), 10) })).sort(
    (a, b) =>
      a.kind - b.kind ||
      Number(N[a.i][1].startsWith("Library/Core/Collection/")) -
        Number(N[b.i][1].startsWith("Library/Core/Collection/")) ||
      b.es.length - a.es.length ||
      a.i - b.i,
  );
}
function filterbuttons() {
  $("filters").innerHTML = group
    .map(
      (g, i) =>
        '<button data-filter="' +
        i +
        '" style="--col:' +
        colors[i] +
        '" class="' +
        (enabled[i] ? "" : "off") +
        '" title="クリックで切り替え、Shift+クリックで単独表示">' +
        g +
        "</button>",
    )
    .join("");
}
function render() {
  filterbuttons();
  $("prev").disabled = pos === 0;
  $("next").disabled = pos === historyIds.length - 1;
  $("crumb").innerHTML =
    "<bdi>" +
    esc(project(root) + "  /  " + N[root][1].split("/").slice(0, -1).join("  /  ")) +
    "  /  <b>" +
    esc(N[root][0]) +
    "</b></bdi>";
  $("meta").textContent =
    fmt(N.length) +
    (mode === "type" ? " 型" : " グループ") +
    "　｜　" +
    fmt(E.length) +
    " 件の参照　｜　" +
    fmt(data.files) +
    " ファイル";
  const limit = Math.max(1, Math.min(16, Number($("width").value) || 4)),
    nodes = [],
    wires = [];
  bounds = [-135, -72, 135, 72];
  function extend(x, y, w, h) {
    bounds = [
      Math.min(bounds[0], x - w / 2),
      Math.min(bounds[1], y - h / 2),
      Math.max(bounds[2], x + w / 2),
      Math.max(bounds[3], y + h / 2),
    ];
  }
  function node(id, x, y, entry, src, dst) {
    let main = id === root,
      w = main ? 258 : 228,
      h = main ? 132 : 87,
      n = N[id],
      col = hue(id);
    extend(x, y, w, h);
    let kinds = main ? [] : [...new Set(entry.es.map((e) => e[2]))].sort((a, b) => gmap[a] - gmap[b]),
      tags = kinds
        .slice(0, 3)
        .map((k) => '<b class="badge" style="color:' + colors[gmap[k]] + '">' + k + "</b>")
        .join("");
    let info = main
      ? '<div class="ell">' +
        esc(project(id)) +
        "　" +
        (mode !== "type" ? "グループ" : n[3] ? "型定義" : "前方宣言") +
        '</div><div class="ell muted">' +
        (mode === "type" ? esc(file(n[1])) + ":" + n[2] : n[6].length + " 型") +
        "</div>"
      : '<div class="ell">' +
        tags +
        '</div><div class="ell muted">' +
        esc(project(id)) +
        "　·　" +
        entry.es.length +
        " 件</div>";
    nodes.push(
      '<div style="left:' +
        (x - w / 2) +
        "px;top:" +
        (y - h / 2) +
        "px;--col:" +
        col +
        '" class="node ' +
        (main ? "primary" : "") +
        '" data-n="' +
        id +
        '" data-link="' +
        (main ? "" : key(src, dst)) +
        '" title="' +
        esc(n[0] + "　" + n[1] + ":" + n[2]) +
        '"><div class="title ell">' +
        esc(n[0]) +
        '</div><div class="body"><div class="tile">' +
        icon(id) +
        '</div><div class="fill stat">' +
        info +
        "</div></div>" +
        (main
          ? '<div class="sub flex"><span class="fill">参照元　' +
            links(root, 1).length +
            "</span><span>依存先　" +
            links(root, 0).length +
            "</span></div>"
          : "") +
        '<i class="pin l"></i><i class="pin r"></i></div>',
    );
  }
  function wire(a, b, x, y, z, t, kind) {
    let from = x + (a === root ? 129 : 114),
      to = z - (b === root ? 129 : 114),
      mid = (from + to) / 2,
      d = "M" + from + " " + y + " C" + mid + " " + y + " " + mid + " " + t + " " + to + " " + t;
    wires.push(
      '<g data-link="' +
        key(a, b) +
        '" fill="none" stroke="' +
        colors[kind] +
        '"><path class="wire" d="' +
        d +
        '" stroke-width="2.35"/><path d="' +
        d +
        '" stroke-width="16" stroke="transparent"/><path d="M' +
        (to - 17) +
        " " +
        (t - 4) +
        ' l7 4 -7 4" stroke-width="2.3"/></g>',
    );
  }
  node(root, 0, 0);
  for (let side of [1, 0])
  {
    const level = Number($(side ? "left" : "right").value);
    if (!level)
    {
      continue;
    }
    let sign = side ? -1 : 1,
      first = links(root, side),
      shown = first.slice(0, limit + expand[side]),
      second = [],
      used = new Set([root, ...shown.map((e) => e.i)]);
    if (level === 2)
    {
      for (const p of shown)
      {
        for (const e of links(p.i, side))
        {
          if (!used.has(e.i))
          {
            second.push({ ...e, parent: p.i });
            used.add(e.i);
          }
        }
      }
    }
    const positions = new Map([[root, [0, 0]]]);
    for (let [dist, arr, total] of [
      [1, shown, first.length],
      [2, second.slice(0, limit + expand[side]), second.length],
    ])
    {
      const more = total > arr.length;
      arr.forEach((v, j) => {
        let x = sign * (dist == 1 ? 369 : 716),
          y = (j - (arr.length - 1) / 2) * 104 - (more ? 22 : 0),
          p = v.parent ?? root,
          [px, py] = positions.get(p);
        positions.set(v.i, [x, y]);
        node(v.i, x, y, v, side ? v.i : p, side ? p : v.i);
        if (side)
        {
          wire(v.i, p, x, y, px, py, v.kind);
        }
        else
        {
          wire(p, v.i, px, py, x, y, v.kind);
        }
      });
      if (more)
      {
        let x = sign * (dist == 1 ? 369 : 716),
          y = (arr.length - 1) * 52 + 51;
        extend(x, y, 228, 32);
        nodes.push(
          '<button class="more" data-more="' +
            side +
            '" style="left:' +
            (x - 114) +
            "px;top:" +
            (y - 16) +
            'px">＋ さらに ' +
            Math.min(4, total - arr.length) +
            " 件を表示　（残り " +
            (total - arr.length) +
            "）</button>",
        );
      }
    }
  }
  $("world").innerHTML = '<svg id="links">' + wires.join("") + "</svg>" + nodes.join("");
  updateAnalysis();
  fit();
  details();
}
function transform() {
  const c = $("canvas");
  $("world").style.transform = "translate(" + tx + "px," + ty + "px) scale(" + scale + ")";
  c.style.backgroundSize = [128, 128, 16, 16].map((s) => s * scale + "px " + s * scale + "px").join(",");
  c.style.backgroundPosition = tx + "px " + ty + "px";
  $("zoom").textContent = Math.round(scale * 100) + "%";
}
function fit() {
  const c = $("canvas"),
    [x, y, u, v] = bounds;
  scale = Math.min(1.23, (c.clientWidth - 52) / (u - x), (c.clientHeight - 58) / (v - y));
  tx = c.clientWidth / 2 - ((u + x) * scale) / 2;
  ty = c.clientHeight / 2 + 7 - ((v + y) * scale) / 2;
  transform();
}
function details() {
  const id = pair ? pair[0] : root;
  let rows = rel[id]
    .filter((e) => enabled[gmap[e[2]]] && (!pair || (pair[0] === e[0] && pair[1] === e[1])))
    .sort((a, b) => gmap[a[2]] - gmap[b[2]] || a[6] - b[6]);
  let methods = [...new Set(rows.filter((e) => e[3]).map((e) => symbol(e, 0) + "::" + e[3]))].sort();
  $("method").innerHTML =
    '<option value="">すべての関数</option>' +
    methods.map((m, i) => '<option value="' + i + '" title="' + esc(m) + '">' + esc(m) + "</option>").join("");
  if (!methods.includes(selected))
  {
    selected = "";
  }
  if (selected)
  {
    $("method").value = methods.indexOf(selected);
    rows = rows.filter((e) => symbol(e, 0) + "::" + e[3] === selected);
  }
  $("method").onchange = () => {
    selected = methods[$("method").value] || "";
    details();
  };
  $("caption").textContent =
    (pair ? N[pair[0]][0] + "  →  " + N[pair[1]][0] : N[root][0]) + "    (" + rows.length + ")";
  $("caption").title = $("caption").textContent;
  $("center").disabled = !pair;
  document.querySelectorAll("[data-link]").forEach((el) => {
    let hit = pair && el.dataset.link === key(...pair);
    el.classList.toggle("selected", !!hit);
    if (el.tagName === "g")
    {
      el.style.opacity = hit ? 1 : 0.69;
      el.querySelector(".wire").style.strokeWidth = hit ? 4 : 2.2;
    }
  });
  $("rows").innerHTML = rows.length
    ? '<table><thead><tr><th style="width:10%">関係</th><th style="width:31%">依存元 / 関数</th><th style="width:22%">依存先</th><th style="width:19%">メンバー・式</th><th style="width:18%">ファイル・行</th></tr></thead><tbody>' +
      rows
        .slice(0, pageSize)
        .map(
          (e) =>
            '<tr data-from="' +
            e[0] +
            '" data-to="' +
            e[1] +
            '"><td style="color:' +
            colors[gmap[e[2]]] +
            '">' +
            e[2] +
            "</td>" +
            [symbol(e, 0) + (e[3] ? "::" + e[3] : ""), symbol(e, 1), e[4], file(e[5]) + ":" + e[6]]
              .map(
                (v, i) =>
                  "<td " +
                  (i === 3 ? 'class="source" data-file="' + esc(e[5]) + '" data-line="' + e[6] + '" ' : "") +
                  'title="' +
                  esc(i == 3 ? e[5] + ":" + e[6] : v) +
                  '">' +
                  esc(v) +
                  "</td>",
              )
              .join("") +
            "</tr>",
        )
        .join("") +
      (rows.length > pageSize
        ? '<tr class="moreRows"><td colspan="5">さらに表示　残り ' + fmt(rows.length - pageSize) + " 件</td></tr>"
        : "") +
      "</tbody></table>"
    : '<div id="empty">この条件で確認できた参照はありません。</div>';
  $("rows").scrollTop = 0;
}
function selectEdge(a, b) {
  pageSize = 300;
  pair = a === undefined ? null : [a, b];
  selected = "";
  details();
  $("details").classList.remove("closed");
  $("collapse").textContent = "⌄";
}
$("world").onclick = (e) => {
  const m = e.target.closest("[data-more]");
  if (m)
  {
    expand[m.dataset.more] += 4;
    render();
    return;
  }
  const l = e.target.closest("[data-link]");
  if (l)
  {
    if (l.dataset.link)
    {
      selectEdge(...l.dataset.link.split("-").map(Number));
    }
    else
    {
      selectEdge();
    }
  }
};
$("world").ondblclick = (e) => {
  const n = e.target.closest("[data-n]");
  if (n)
  {
    go(+n.dataset.n);
  }
};
$("rows").onclick = (e) => {
  const cell = e.target.closest("[data-file]");
  if (cell)
  {
    jump(cell.dataset.file, +cell.dataset.line);
    return;
  }
  if (e.target.closest(".moreRows"))
  {
    const scroll = $("rows").scrollTop;
    pageSize += 300;
    details();
    $("rows").scrollTop = scroll;
    return;
  }
  const t = e.target.closest("tr[data-from]");
  if (t && !pair)
  {
    selectEdge(+t.dataset.from, +t.dataset.to);
  }
};
$("rows").ondblclick = (e) => {
  if (e.target.closest("[data-file]"))
  {
    return;
  }
  const t = e.target.closest("tr[data-from]");
  if (t)
  {
    go(+t.dataset.to === root ? +t.dataset.from : +t.dataset.to);
  }
};
$("showall").onclick = () => selectEdge();
$("center").onclick = () => {
  if (pair)
  {
    go(pair[1] === root ? pair[0] : pair[1]);
  }
};
$("collapse").onclick = () => {
  $("collapse").textContent = $("details").classList.toggle("closed") ? "⌃" : "⌄";
};
$("project").innerHTML += [...new Set(original.nodes.map((n) => n[4]))]
  .sort()
  .map((p) => "<option>" + esc(p) + "</option>")
  .join("");
$("search").oninput = showList;
$("project").onchange = showList;
$("list").onclick = (e) => {
  let b = e.target.closest("button");
  if (b)
  {
    go(+b.dataset.id);
  }
};
$("search").onkeydown = (e) => {
  if (e.key === "Enter")
  {
    $("list").querySelector("button")?.click();
  }
};
$("prev").onclick = () => back(-1);
$("next").onclick = () => back(1);
$("home").onclick = () => go(start);
$("filters").onclick = (e) => {
  let i = e.target.dataset.filter;
  if (i == null)
  {
    return;
  }
  if (e.shiftKey)
  {
    enabled.fill(false);
  }
  enabled[i] = !enabled[i];
  pair = null;
  selected = "";
  render();
};
for (const id of ["width", "left", "right"])
{
  $(id).onchange = () => {
    if (id === "width")
    {
      $("width").value = Math.max(1, Math.min(16, parseInt($("width").value) || 4));
    }
    expand = [0, 0];
    pair = null;
    render();
  };
}
$("fit").onclick = fit;
$("reset").onclick = () => {
  enabled.fill(true);
  $("width").value = 4;
  $("left").value = $("right").value = 1;
  $("search").value = $("project").value = "";
  go(root);
};
$("scope").innerHTML =
  "<p>" +
  esc(original.solution) +
  "　/　" +
  esc(original.config) +
  "</p><p>" +
  Object.entries(original.projects)
    .map(([p, x]) => esc(p) + "　" + x[0] + " ソース　" + x[1] + " ヘッダー")
    .join("<br>") +
  "</p><p>定義あり " +
  fmt(original.nodes.filter((n) => n[3]).length) +
  " 型、前方宣言のみ " +
  original.nodes.filter((n) => !n[3]).length +
  " 型。</p>";
$("diagnostics").textContent = Object.entries(original.errors)
  .map(([path, error]) => path + "\n" + error)
  .join("\n\n");
$("badge").textContent = original.config + "　失敗 " + Object.keys(original.errors).length + " 件";
$("about").onclick = () => $("info").showModal();
$("save").onclick = () => {
  let sym = (i) => ({
    name: N[i][0],
    file: N[i][1],
    line: N[i][2],
    definition: !!N[i][3],
    project: N[i][4],
    usr: N[i][5],
  });
  let dataOut = {
    solution: original.solution,
    config: original.config,
    symbol: sym(root),
    references: rel[root].map(([a, b, kind, method, expression, file, line, column]) => ({
      from: sym(a),
      to: sym(b),
      kind,
      method,
      expression,
      file,
      line,
      column,
    })),
  };
  const url = URL.createObjectURL(new Blob([JSON.stringify(dataOut, null, 2)], { type: "application/json" }));
  let a = document.createElement("a");
  a.href = url;
  a.download = N[root][0].replace(/[^a-z0-9_]/gi, "_") + ".json";
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
};
let drag = null;
const c = $("canvas");
c.onpointerdown = (e) => {
  if (e.target.closest("[data-link],[data-more]") && e.button !== 1)
  {
    return;
  }
  drag = [e.clientX - tx, e.clientY - ty];
  c.setPointerCapture(e.pointerId);
  c.classList.add("drag");
};
c.onpointermove = (e) => {
  if (drag)
  {
    tx = e.clientX - drag[0];
    ty = e.clientY - drag[1];
    transform();
  }
};
c.onpointerup = c.onpointercancel = () => {
  drag = null;
  c.classList.remove("drag");
};
c.onwheel = (e) => {
  e.preventDefault();
  const b = c.getBoundingClientRect(),
    x = e.clientX - b.x,
    y = e.clientY - b.y,
    s = Math.max(0.13, Math.min(2.3, scale * Math.exp(-e.deltaY * 0.0013)));
  tx = x - ((x - tx) * s) / scale;
  ty = y - ((y - ty) * s) / scale;
  scale = s;
  transform();
};
document.onkeydown = (e) => {
  if (e.ctrlKey && e.key === "k")
  {
    e.preventDefault();
    $("search").focus();
    $("search").select();
  }
  else if (e.altKey && ["ArrowLeft", "ArrowRight"].includes(e.key))
  {
    e.preventDefault();
    back(e.key === "ArrowLeft" ? -1 : 1);
  }
  else if (e.target.tagName !== "INPUT" && e.key.toLowerCase() === "f")
  {
    fit();
  }
};
