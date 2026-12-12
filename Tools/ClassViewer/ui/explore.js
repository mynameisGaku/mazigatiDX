// SPDX-License-Identifier: MIT
// 現在の表示幅や深さにかかわらず、有効な関係をすべて調べる。
let graph, parts, previous;
const broken = Graph.violations(original, original.rules);
$("ruleCount").textContent = broken.length;
function updateAnalysis() {
  const sig = mode + enabled.join("");
  if (sig === previous)
  {
    return;
  }
  graph = Graph.adjacency(
    N.length,
    E.filter((e) => enabled[gmap[e[2]]]),
  );
  parts = Graph.cycles(graph);
  $("cycleCount").textContent = parts.length;
  previous = sig;
}
function report(title, markup) {
  $("heading").textContent = title;
  $("report").innerHTML = markup;
  if (!$("analysis").open)
  {
    $("analysis").showModal();
  }
}
function nodeButton(i, types = N) {
  const n = types[i];
  return (
    "<button data-" +
    (types === N ? "node" : "type") +
    '="' +
    i +
    '" title="' +
    esc(n[1]) +
    ":" +
    n[2] +
    '">' +
    esc(n[0]) +
    "</button>"
  );
}
// 経路の矢印から対応する直接参照の根拠に戻れる。
function route(chain) {
  if (!chain.length)
  {
    return "<p>有効な関係では到達できません。</p>";
  }
  return chain
    .map(
      (v, j) =>
        (j
          ? '<button class="route" title="この区間の根拠を見る" data-edge="' +
            chain[j - 1] +
            "," +
            v +
            '">→</button>'
          : "") + nodeButton(v),
    )
    .join("");
}
$("analysis").onclick = (e) => {
  const d = e.target.closest("button")?.dataset;
  if (!d)
  {
    return;
  }
  if (d.node != null)
  {
    $("analysis").close();
    go(+d.node);
  }
  if (d.type != null)
  {
    $("analysis").close();
    showMode("type", +d.type);
  }
  if (d.edge)
  {
    $("analysis").close();
    const [a, b] = d.edge.split(",").map(Number);
    go(a);
    selectEdge(a, b);
  }
  if (d.jump)
  {
    jump(d.jump, +d.line);
  }
  if (d.rule != null)
  {
    const r = broken[+d.rule];
    $("analysis").close();
    enabled.fill(true);
    showMode("type", r.a);
    selectEdge(r.a, r.b);
  }
};
$("unfold").onclick = () =>
  report("所属クラス　" + N[root][1], N[root][6].map((i) => nodeButton(i, original.nodes)).join(""));
$("cycles").onclick = () => {
  report(
    "循環を含むグループ　" + parts.length + " 件",
    '<p class="muted">同じグループ内では相互に到達できます。調べたい型を選ぶと、その型を通る閉路を一つ表示します。矢印で各区間の根拠を確認できます。</p>' +
      parts
        .map((p, i) => {
          const v = p.includes(root) ? root : p[0];
          return (
            '<details class="item" ' +
            (p.includes(root) ? "open" : "") +
            "><summary>" +
            esc(N[v][0]) +
            "　(" +
            p.length +
            ')</summary><select class="cycle" data-part="' +
            i +
            '">' +
            p
              .map(
                (x) =>
                  '<option value="' +
                  x +
                  '" ' +
                  (x === v ? "selected" : "") +
                  ">" +
                  esc(N[x][0] + "　" + N[x][1]) +
                  "</option>",
              )
              .join("") +
            "</select><div>" +
            route(Graph.closedPath(graph.out, p, v)) +
            "</div></details>"
          );
        })
        .join(""),
  );
  for (const s of document.querySelectorAll(".cycle"))
  {
    s.onchange = () =>
      (s.nextElementSibling.innerHTML = route(Graph.closedPath(graph.out, parts[+s.dataset.part], +s.value)));
  }
};
$("impact").onclick = () => {
  const tree = Graph.walk(graph.incoming, root),
    items = tree.queue.slice(1),
    direct = graph.incoming[root].size;
  report(
    "変更の影響候補　" + N[root][0],
    "<p>直接 " +
      direct +
      " 件　間接 " +
      (items.length - direct) +
      ' 件　<span class="muted">展開すると選択した型までの最短経路が表示されます。</span></p>' +
      items
        .map(
          (i) =>
            '<details class="item" data-id="' +
            i +
            '"><summary>' +
            tree.distance.get(i) +
            " 段　" +
            esc(N[i][0]) +
            '　<small class="muted">' +
            esc(N[i][1]) +
            "</small></summary><div></div></details>",
        )
        .join(""),
  );
  for (const det of document.querySelectorAll("details[data-id]"))
  {
    det.ontoggle = () => {
      if (det.open)
      {
        det.lastElementChild.innerHTML = route(tree.path(+det.dataset.id).reverse());
      }
    };
  }
};
$("path").onclick = () => {
  report(
    "依存経路の検索",
    "<p>出発点　" +
      esc(N[root][0]) +
      '</p><input type="search" id="query" placeholder="依存先の名前・パス"><select id="dest" size="8"></select><div id="result"></div>',
  );
  const tree = Graph.walk(graph.out, root);
  const choose = () => {
    const path = tree.path(+$("dest").value);
    $("result").innerHTML = $("dest").value
      ? (path.length ? "<p>最短 " + (path.length - 1) + " 段</p>" : "") + route(path)
      : "候補なし";
  };
  $("query").oninput = () => {
    const q = $("query").value.toLowerCase().trim();
    $("dest").innerHTML = N.map((n, i) =>
      i !== root && (n[0] + " " + n[1]).toLowerCase().includes(q)
        ? '<option value="' + i + '">' + esc(n[0] + "　" + n[1] + ":" + n[2]) + "</option>"
        : "",
    ).join("");
    $("dest").selectedIndex = 0;
    choose();
  };
  $("dest").onchange = choose;
  $("query").oninput();
  $("query").focus();
};
$("rules").onclick = () => {
  report(
    "設計規約の違反候補　" + broken.length + " 件",
    '<p class="muted">型の宣言元を rules.json と照合します。関係の表示フィルターは適用しません。</p>' +
      original.rules.map((r) => "<div>" + esc(r.name) + "</div>").join("") +
      broken
        .map(
          (r, i) =>
            '<div class="item">' +
            esc(r.rule) +
            '<br><button data-rule="' +
            i +
            '">' +
            esc(original.nodes[r.a][0] + " → " + original.nodes[r.b][0]) +
            "</button>　" +
            r.edges.length +
            ' 件　<button data-jump="' +
            esc(r.edges[0][5]) +
            '" data-line="' +
            r.edges[0][6] +
            '">' +
            esc(file(r.edges[0][5])) +
            ":" +
            r.edges[0][6] +
            "</button></div>",
        )
        .join(""),
  );
};
const saved = original.nodes.findIndex((n) => n[5] === parent.focusedUSR);
let initial = saved >= 0 ? saved : original.nodes.findIndex((n) => n[0] === "CModelSceneView");
if (initial < 0)
{
  initial = Math.max(0, original.edges[0]?.[0] ?? 0);
}
new ResizeObserver(fit).observe(c);
showMode("type", initial);
if (saved < 0 && links(root, 0).length)
{
  selectEdge(root, links(root, 0)[0].i);
}
