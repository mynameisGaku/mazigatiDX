// SPDX-License-Identifier: MIT
const $ = (id) => document.getElementById(id),
  panel = document.querySelector("iframe");
let version = 0,
  selection = null,
  current = null,
  closed = false;
async function api(name, body = {}) {
  const response = await fetch(name, {
    method: "POST",
    headers: { "Content-Type": "application/json", "X-Viewer": "1" },
    body: JSON.stringify(body),
  });
  const result = await response.json();
  if (!response.ok)
  {
    throw new Error(result.error || "操作に失敗しました");
  }
  return result;
}
function notify(error) {
  $("reason").textContent = error.message || error;
  if (!$("message").open)
  {
    $("message").showModal();
  }
}
function options(sel) {
  selection = sel;
  $("path").textContent = sel.name;
  $("config").replaceChildren(...sel.configs.map((name) => new Option(name, name)));
  $("config").value = sel.config || sel.configs.find((x) => x === "Release|x64") || sel.configs[0];
  $("workers").replaceChildren(
    new Option("自動（現在の目安 " + sel.recommended + "）", "0"),
    ...Array.from({ length: 32 }, (_, i) => new Option("最大 " + (i + 1), String(i + 1))),
  );
  $("workers").value = String(sel.workers ?? 0);
  $("vendor").checked = !!sel.vendor;
  $("include").value = sel.include || "";
  $("fresh").checked = false;
  $("auto").checked = sel.auto ?? true;
  $("options").showModal();
}
$("choose").onclick = $("start").onclick = async () => {
  try
  {
    $("choose").disabled = $("start").disabled = true;
    const sel = await api("pick");
    if (sel.name)
    {
      options(sel);
    }
  }
  catch (e)
  {
    notify(e);
  }
  finally {
    $("choose").disabled = $("start").disabled = false;
  }
};
$("dismiss").onclick = () => $("options").close();
$("scan").onclick = async () => {
  const opts = {
    ...selection,
    include: $("include").value.trim(),
    config: $("config").value,
    workers: Number($("workers").value),
    vendor: $("vendor").checked,
    fresh: $("fresh").checked,
    auto: $("auto").checked,
  };
  try
  {
    await api("scan", opts);
    $("options").close();
  }
  catch (e)
  {
    notify(e);
  }
};
$("again").onclick = () => options({ ...current, auto: $("watch").checked });
$("watch").onchange = () => api("watch", { auto: $("watch").checked }).catch(notify);
$("cancel").onclick = () => api("stop").catch(notify);
$("quit").onclick = async () => {
  closed = true;
  await api("exit");
  window.close();
  document.body.replaceChildren("ビューアを終了しました。このウィンドウを閉じてください。");
};
$("status").onclick = () => notify($("status").title);
window.jump = (file, line) => api("jump", { file, line, version }).catch(notify);
async function poll() {
  if (closed)
  {
    return;
  }
  try
  {
    const s = await api("status");
    $("watch").checked = s.auto;
    $("watch").disabled = !s.version || s.busy;
    $("status").textContent = $("status").title = s.status;
    $("report").textContent = s.status;
    $("cancel").hidden = !s.busy;
    $("again").disabled = s.busy || !s.current;
    $("indicator").style.background = s.busy
      ? "#f6c268"
      : s.status.includes("更新できません")
        ? "#fc796a"
        : "#73c7a1";
    if (!s.busy && s.version !== version)
    {
      const data = await api("data");
      const same = current?.name === s.current.name;
      current = s.current;
      window.focusedUSR = same ? panel.contentWindow?.selectedType?.() : null;
      window.snapshot = data;
      version = s.version;
      $("solution").textContent = data.solution;
      $("solution").title = current.name;
      document.title = data.solution + " ｜ クラス参照ビューア";
      $("intro").hidden = !!data.nodes.length;
      panel.hidden = !data.nodes.length;
      if (!data.nodes.length)
      {
        $("report").textContent = "この構成で見つかったクラスはありません。";
      }
      panel.src = data.nodes.length ? "viewer.html?v=" + version : "about:blank";
      if (Object.keys(data.errors).length)
      {
        notify("一部を解析できませんでした。詳細は「解析範囲」で確認できます。");
      }
    }
  }
  catch (e)
  {
    $("status").textContent = "接続できません。ビューアを起動し直してください。";
    $("report").textContent = e.message;
  }
  if (!closed)
  {
    setTimeout(poll, 850);
  }
}
poll();
