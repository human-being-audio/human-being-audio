"use strict";
const $ = (q) => document.querySelector(q);
const films = JSON.parse($("#films").textContent);
const ready = films.filter((f) => f.ready);
const video = $("video");
const note = $("#note");
const modal = $("dialog");
const starts = [0, 5.6, 16.8, 28, 39.2, 50.4];
const positions = new Map();
const key = "hba-product-sessions-v1";
const pad = (n) => String(n).padStart(2, "0");
const clock = (t) =>
  Math.floor(t / 60) +
  ":" +
  pad(Math.floor(t % 60)) +
  "." +
  Math.floor((t * 10 + 0.00001) % 10);
const label = (v) => (v === "draft" ? "Draft" : "Current");
let active,
  version,
  queue = false,
  notes = {},
  storage = true,
  captionURL;
try {
  notes = JSON.parse(localStorage.getItem(key) || "{}");
} catch {
  storage = false;
}

function element(tag, text, cls) {
  const el = document.createElement(tag);
  if (text) el.textContent = text;
  if (cls) el.className = cls;
  return el;
}

function drawList() {
  const filter = $("#filter").value;
  const visible = films.filter(
    (f) =>
      filter === "all" ||
      filter === f.kind ||
      (filter === "notes" && notes[f.slug]),
  );
  $("#count").textContent =
    visible.length + (visible.length === 1 ? " film" : " films");
  const list = $("#list");
  const previous = list.scrollTop;
  list.replaceChildren();
  for (const f of visible) {
    const row = element("button", "", "entry");
    row.setAttribute("aria-current", f === active);
    row.dataset.slug = f.slug;
    row.style.setProperty("--dot", f.tint);
    row.classList.toggle("annotated", Boolean(notes[f.slug]));
    const img = element("img");
    img.src = f.ready
      ? "Sessions/" + f.slug + ".jpg"
      : "Current/" + f.slug + ".webp";
    img.alt = "";
    const title = element("span", f.name);
    title.append(element("small", f.ready ? f.role : "Draft pending"));
    row.append(element("span", pad(films.indexOf(f) + 1), "num"), img, title);
    row.onclick = () => choose(f);
    list.append(row);
  }
  if (!visible.length)
    list.append(element("small", "Write a note to add a film here."));
  list.scrollTop = previous;
}

function reveal() {
  const row = $(".entry[aria-current=true]");
  if (!row) return;
  const list = $("#list");
  if (list.scrollHeight <= list.clientHeight) return;
  const rect = row.getBoundingClientRect(),
    container = list.getBoundingClientRect();
  if (rect.top < container.top) list.scrollTop += rect.top - container.top;
  if (rect.bottom > container.bottom)
    list.scrollTop += rect.bottom - container.bottom;
}

function noteState() {
  $("#saved").textContent = storage
    ? notes[active.slug]
      ? "Saved in this browser"
      : "Local notes"
    : "Export before closing";
  $("#export").disabled = !Object.keys(notes).length;
}
note.oninput = () => {
  const hadNote = Boolean(notes[active.slug]);
  if (note.value.trim()) notes[active.slug] = note.value;
  else delete notes[active.slug];
  if (storage) {
    try {
      localStorage.setItem(key, JSON.stringify(notes));
    } catch {
      storage = false;
    }
  }
  noteState();
  if (hadNote !== Boolean(notes[active.slug])) drawList();
};
$("#stamp").onclick = () => {
  video.pause();
  note.value =
    (note.value ? note.value.trimEnd() + "\n" : "") +
    "[" +
    label(version) +
    " " +
    clock(video.currentTime) +
    "] ";
  note.focus();
  note.oninput();
};
$("#export").onclick = () => {
  const body = films
    .filter((f) => notes[f.slug])
    .map((f) => "## " + f.name + "\n\n" + notes[f.slug].trim())
    .join("\n\n");
  const link = element("a");
  link.href = URL.createObjectURL(
    new Blob(["# Product Sessions\n\n" + body + "\n"], {
      type: "text/markdown",
    }),
  );
  link.download = "HBA - Product Sessions - Notes.md";
  link.click();
  URL.revokeObjectURL(link.href);
};

function update() {
  const now = video.currentTime;
  $("#stamp").textContent = "+ " + clock(now);
  if (version !== "draft") {
    $("#detail").textContent = active.ready
      ? "Current website film"
      : "Current website film · Draft pending";
    return;
  }
  const index = starts.findLastIndex((t) => t <= now + 0.001);
  [...$("#chapters").children].forEach((button, i) =>
    button.setAttribute("aria-current", i === index),
  );
  const chapter = active.chapters[index - 1];
  const detail = $("#detail");
  if (!chapter) {
    detail.textContent = index === 0 ? active.prompt : "Human Being Audio";
    return;
  }
  detail.textContent = chapter.detail;
  if (chapter.before)
    detail.prepend(
      element("b", now - starts[index] < 5.6 ? chapter.before : chapter.after),
    );
}

function jump(i) {
  video.currentTime = starts[i];
  update();
}
function setQueue(on) {
  queue = on;
  $("#all").setAttribute("aria-pressed", on);
  $("#all span").textContent = on ? "Stop all" : "Play all";
}
function play() {
  video.play().catch((err) => {
    if (err.name !== "AbortError") {
      setQueue(false);
      $("#error").textContent =
        "Playback paused. Press play to continue or check the video file.";
      $("#error").hidden = false;
    }
  });
}

function show(f, cut, shouldPlay, reset = false) {
  if (active)
    positions.set(active.slug + version, video.ended ? 0 : video.currentTime);
  video.pause();
  active = f;
  version = cut;
  location.hash = f.slug;
  const draft = cut === "draft";
  document.documentElement.style.setProperty("--tint", f.tint);
  $("h1").textContent = f.name;
  $("#role").textContent = f.role;
  $("#label").textContent = f.name + " notes";
  note.value = notes[f.slug] || "";
  noteState();
  $("#draft").disabled = !f.ready;
  $("#draft").setAttribute("aria-pressed", draft);
  $("#current").setAttribute("aria-pressed", !draft);
  $("#error").hidden = true;
  const base = (draft ? "Sessions/" : "Current/") + f.slug;
  video.poster = base + (draft ? ".jpg" : ".webp");
  video.replaceChildren();
  if (captionURL) URL.revokeObjectURL(captionURL);
  if (draft) {
    const track = element("track");
    track.kind = "captions";
    track.srclang = "en";
    track.label = "English";
    captionURL = URL.createObjectURL(
      new Blob([f.captions], { type: "text/vtt" }),
    );
    track.src = captionURL;
    video.append(track);
  }
  video.src = base + ".mp4";
  const position = reset ? 0 : positions.get(f.slug + cut) || 0;
  if (position) video.currentTime = position;
  const chapters = $("#chapters");
  chapters.replaceChildren();
  if (draft) {
    ["Opening", ...f.chapters.map((c) => c.title), "End card"].forEach(
      (title, i) => {
        const button = element("button", title);
        button.prepend(element("span", clock(starts[i])));
        button.onclick = () => jump(i);
        chapters.append(button);
      },
    );
  }
  update();
  drawList();
  reveal();
  if (shouldPlay) play();
}

function choose(f) {
  const wasBrowsing = Boolean(active);
  const shouldPlay = !video.paused;
  setQueue(false);
  show(f, f.ready ? "draft" : "current", shouldPlay);
  if (wasBrowsing && matchMedia("(max-width:850px)").matches)
    $(".heading").scrollIntoView();
}
function step(n) {
  const list = [...document.querySelectorAll(".entry")];
  if (!list.length) return;
  const i = list.findIndex(
    (row) => row.getAttribute("aria-current") === "true",
  );
  list[i < 0 ? 0 : (i + n + list.length) % list.length].click();
}
function compare(cut) {
  if (cut === version || !active.ready) return;
  setQueue(false);
  show(active, cut, !video.paused);
}
$("#all").disabled = !ready.length;
$("#all").onclick = () => {
  if (queue) {
    video.pause();
    setQueue(false);
    return;
  }
  $("#filter").value = "all";
  setQueue(true);
  show(ready[0], "draft", true, true);
};
video.onended = () => {
  if (!queue) return;
  const next = ready[ready.indexOf(active) + 1];
  if (!next) {
    setQueue(false);
    return;
  }
  show(next, "draft", true, true);
};
video.onerror = () => {
  setQueue(false);
  $("#error").textContent =
    "Cannot read " +
    active.name +
    ". Check the " +
    label(version).toLowerCase() +
    " movie in the screening folder.";
  $("#error").hidden = false;
};
video.ontimeupdate = update;
video.onplay = () => {
  $("#error").hidden = true;
};
$("#draft").onclick = () => compare("draft");
$("#current").onclick = () => compare("current");
$("#prev").onclick = () => step(-1);
$("#next").onclick = () => step(1);
$("#filter").onchange = drawList;
$("#keys").onclick = () => modal.showModal();
window.addEventListener("hashchange", () => {
  const target = films.find((f) => f.slug === location.hash.slice(1));
  if (target && target !== active) choose(target);
});
document.onkeydown = (e) => {
  if (e.metaKey || e.ctrlKey || e.altKey || modal.open) return;
  if (e.target === note || e.target === $("#filter")) {
    if (e.key === "Escape") e.target.blur();
    return;
  }
  const key = e.key.toLowerCase();
  if (key === " " && e.target !== video) video.paused ? play() : video.pause();
  else if (key === "arrowleft" && e.target !== video) step(-1);
  else if (key === "arrowright" && e.target !== video) step(1);
  else if (key === "a") compare("draft");
  else if (key === "b") compare("current");
  else if (key === "n") $("#stamp").click();
  else if (key === "?") modal.showModal();
  else if (/^[1-6]$/.test(key) && version === "draft") jump(Number(key) - 1);
  else return;
  e.preventDefault();
};
$("#status").textContent =
  ready.length === films.length
    ? "Draft screening"
    : ready.length + " / " + films.length + " ready";
choose(
  films.find((f) => f.slug === location.hash.slice(1)) || ready[0] || films[0],
);
