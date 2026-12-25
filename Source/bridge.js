// Puente entre el plugin y la gráfica. El HTML original no se modifica.
(() => {
  const send = (name, data) => window.__JUCE__.backend.emitEvent(name, data ?? 0);
  const on = (name, fn) => window.__JUCE__.backend.addEventListener(name, fn);
  let frozen = false, stem = false;

  // "Exportar imagen" y "Guardar plantilla" descargan con un enlace: aquí lo recibe el plugin.
  const click = HTMLAnchorElement.prototype.click;
  HTMLAnchorElement.prototype.click = function () {
    if (this.download && this.href.startsWith("data:image/png"))
      return send("png", { name: this.download, data: this.href });
    if (this.download && this.href.startsWith("blob:")) {
      const t = {
        title: document.getElementById("chart-title-input").value.trim() || "Sin título",
        freqs: bands.map(b => b.freq)
      };
      PLANTILLA_TITULO = t.title;
      PLANTILLA_FREQS = t.freqs;
      return send("template", t);
    }
    return click.call(this);
  };

  const sendFreqs = () => send("freqs", bands.map(b => parseFreqToHz(b.freq) || 0));

  function start() {
    const bar = document.createElement("div");
    bar.className = "btn-row";
    bar.style.marginBottom = "12px";
    bar.innerHTML =
      '<button id="p-freeze" style="background:#2255cc;color:#fff;">❄ Freeze</button>' +
      '<button id="p-reset" style="background:#cc7700;color:#fff;">⟲ Reiniciar máximos</button>' +
      '<button id="p-folder" style="background:#777;color:#fff;">📁 Carpeta</button>' +
      '<button id="p-stem" style="color:#fff;"></button>' +
      '<label style="font-size:12px;color:#555;">Ajuste (dB) <input id="p-offset" type="number" step="1" min="-24" max="24" value="0"></label>' +
      '<span id="p-status" style="font-size:12px;color:#227744;"></span>';
    document.body.prepend(bar);

    const $ = id => document.getElementById(id);
    const paintFreeze = () => {
      $("p-freeze").textContent = frozen ? "▶ Seguir midiendo" : "❄ Freeze";
      $("p-freeze").style.background = frozen ? "#cc3333" : "#2255cc";
    };
    $("p-freeze").onclick = () => { frozen = !frozen; paintFreeze(); send("freeze", frozen); };
    const paintStem = () => {
      $("p-stem").textContent = "Compensar stem: " + (stem ? "SÍ" : "NO");
      $("p-stem").style.background = stem ? "#227744" : "#777";
    };
    paintStem();
    $("p-stem").onclick = () => { stem = !stem; paintStem(); send("stem", stem); };
    $("p-reset").onclick = () => send("reset");
    $("p-folder").onclick = () => send("folder");
    $("p-offset").onchange = e => send("offset", parseFloat(e.target.value) || 0);

    // "Reiniciar todo" también reinicia los máximos (si se confirma).
    const resetAllOriginal = window.resetAll;
    window.resetAll = () => {
      const before = bands;
      resetAllOriginal();
      if (bands !== before) { send("reset"); sendFreqs(); }
    };

    document.addEventListener("change", e => {
      if (e.target.id && e.target.id.startsWith("freq-")) sendFreqs();
    });

    on("init", s => {
      const t = s.template;
      if (t && Array.isArray(t.freqs) && t.freqs.length === bands.length) {
        PLANTILLA_TITULO = t.title;
        PLANTILLA_FREQS = t.freqs;
        bands = t.freqs.map(f => ({ freq: f, db: "" }));
        $("chart-title-input").value = t.title;
        $("chart-heading").textContent = t.title;
        buildTable();
        buildBars();
      }
      frozen = !!s.frozen;
      paintFreeze();
      stem = !!s.stem;
      paintStem();
      $("p-offset").value = s.offset;
      sendFreqs();
    });

    on("levels", values => {
      values.forEach((v, i) => {
        if (!bands[i]) return;
        bands[i].db = v < DB_MIN ? "" : String(Math.min(v, DB_MAX));
        const input = $("db-" + i);
        if (input) { input.value = bands[i].db; input.classList.remove("invalid"); }
      });
      buildBars();
    });

    on("status", text => { $("p-status").textContent = text; });
    send("ready");
  }

  window.addEventListener("load", start);
})();
