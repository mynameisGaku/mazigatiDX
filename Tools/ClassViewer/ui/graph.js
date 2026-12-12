// SPDX-License-Identifier: MIT
// ソース位置は元の参照に残す。折り畳みと到達性の計算で型情報を失わない。
const Graph = (() => {
  function groupName(n, mode) {
    const directory = n[1].split("/").slice(0, -1);
    if (mode === "project")
    {
      return n[4];
    }
    if (mode === "module")
    {
      return directory.slice(0, directory[0] === "Library" ? 2 : 1).join("/") || n[4];
    }
    return directory.join("/") || ".";
  }
  function fold(original, mode) {
    if (mode === "type")
    {
      return { ...original, lookup: original.nodes.map((_, i) => i) };
    }
    const groups = new Map(),
      nodes = [],
      edges = [];
    const lookup = original.nodes.map((n, i) => {
      const name = groupName(n, mode),
        k = JSON.stringify([n[4], name]);
      if (!groups.has(k))
      {
        groups.set(k, nodes.length);
        nodes.push([name.split("/").pop(), name, 0, 1, n[4], k, []]);
      }
      const id = groups.get(k);
      nodes[id][6].push(i);
      return id;
    });
    for (const [a, b, ...rest] of original.edges)
    {
      if (lookup[a] !== lookup[b])
      {
        edges.push([lookup[a], lookup[b], ...rest, a, b]);
      }
    }
    return { ...original, nodes, edges, lookup };
  }
  // 同じ型の対が何度現れても、グラフ探索では一つの辺にする。
  function adjacency(size, edges) {
    const make = () => Array.from({ length: size }, () => new Set());
    const out = make(),
      incoming = make();
    for (const [a, b] of edges)
    {
      out[a].add(b);
      incoming[b].add(a);
    }
    return { out, incoming };
  }
  // 幅優先探索。逆向きなら変更の影響範囲と、その経路を返せる。
  function walk(adj, root, allowed = null) {
    const queue = [root],
      prev = new Map([[root, null]]),
      distance = new Map([[root, 0]]);
    for (let i = 0; i < queue.length; i++)
    {
      const a = queue[i];
      for (const b of adj[a])
      {
        if (prev.has(b) || (allowed && !allowed.has(b)))
        {
          continue;
        }
        prev.set(b, a);
        distance.set(b, distance.get(a) + 1);
        queue.push(b);
      }
    }
    return {
      distance,
      queue,
      path(id) {
        if (!prev.has(id))
        {
          return [];
        }
        const result = [];
        while (id != null)
        {
          result.push(id);
          id = prev.get(id);
        }
        return result.reverse();
      },
    };
  }
  // 強連結成分を反復処理で求める。大きな依存グラフでも JS の再帰上限に達しない。
  function cycles({ out, incoming }) {
    const order = [],
      seen = new Set(),
      result = [];
    for (let i = 0; i < out.length; i++)
    {
      if (seen.has(i))
      {
        continue;
      }
      const stack = [i];
      while (stack.length)
      {
        const a = stack.pop();
        if (a < 0)
        {
          order.push(~a);
          continue;
        }
        if (seen.has(a))
        {
          continue;
        }
        seen.add(a);
        stack.push(~a);
        for (const b of out[a])
        {
          if (!seen.has(b))
          {
            stack.push(b);
          }
        }
      }
    }
    seen.clear();
    for (const first of order.reverse())
    {
      if (seen.has(first))
      {
        continue;
      }
      const stack = [first],
        part = [];
      while (stack.length)
      {
        const x = stack.pop();
        if (seen.has(x))
        {
          continue;
        }
        seen.add(x);
        part.push(x);
        for (const b of incoming[x])
        {
          if (!seen.has(b))
          {
            stack.push(b);
          }
        }
      }
      if (part.length > 1 || out[first].has(first))
      {
        result.push(part);
      }
    }
    return result.sort((a, b) => b.length - a.length);
  }
  // 実在する閉路を一つ返す。成分内の全ノードを順に並べても経路とは限らない。
  function closedPath(out, part, start) {
    const allowed = new Set(part);
    for (const next of out[start])
    {
      if (allowed.has(next))
      {
        return [start, ...walk(out, next, allowed).path(start)];
      }
    }
    return [];
  }
  // 規約は折り畳み前の型の定義位置で照合する。パス部分の境界を必ず一致させる。
  function violations(original, rules) {
    const inside = (file, folder) =>
      (file + "/").toLowerCase().startsWith(folder.replaceAll("\\", "/").replace(/\/+$/, "").toLowerCase() + "/");
    const result = [];
    for (const rule of rules)
    {
      const matches = new Map();
      for (const e of original.edges)
      {
        const [a, b, kind] = e;
        if (rule.kinds?.length && !rule.kinds.includes(kind))
        {
          continue;
        }
        if (!inside(original.nodes[a][1], rule.from) || !inside(original.nodes[b][1], rule.to))
        {
          continue;
        }
        const key = a + ":" + b;
        if (!matches.has(key))
        {
          matches.set(key, { rule: rule.name, a, b, edges: [] });
        }
        matches.get(key).edges.push(e);
      }
      result.push(...matches.values());
    }
    return result;
  }
  return { fold, adjacency, walk, cycles, closedPath, violations };
})();
if (typeof module !== "undefined")
{
  module.exports = Graph;
}
