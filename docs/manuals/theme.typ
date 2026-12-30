// SPDX-License-Identifier: MIT
// Layout of the manuals: cover, running heads, tables, message layouts,
// decision records, notes and block diagrams.

#let navy = rgb("#0A2540")
#let blue = rgb("#1B6CA8")
#let sky = rgb("#E9F1F8")
#let mist = rgb("#F5F8FB")
#let line-gray = rgb("#C9D3DD")
#let muted = rgb("#53626F")
#let ink = rgb("#16232F")
#let amber = rgb("#F2B705")
#let orange = rgb("#C8590A")
#let red = rgb("#B3261E")

#let mono = "IBM Plex Mono"
#let sans = "IBM Plex Sans"

// ---- Artwork of the cover: a chip with its traces and a vibration signal ----

#let cover-art(w, h) = box(width: w, height: h, clip: true, {
  let c = rgb("#FFFFFF").transparentize(86%)
  let cc = rgb("#FFFFFF").transparentize(72%)
  let cx = w * 0.80
  let cy = h * 0.34
  let s = 46mm
  let pins = 9
  for i in range(pins) {
    let o = -s / 2 + s * (i + 0.5) / pins
    let k = i - (pins - 1) / 2
    // to the left
    let bend = 14mm + 3.2mm * calc.abs(k)
    let far = o * 2.0
    let far-end = 74mm + 3mm * calc.abs(k)
    place(top + left, curve(stroke: 0.7pt + c,
      curve.move((cx - s / 2, cy + o)), curve.line((cx - s / 2 - bend, cy + o)),
      curve.line((cx - s / 2 - bend - calc.abs(far - o), cy + far)), curve.line((far-end, cy + far))))
    place(top + left, dx: far-end - 0.9mm, dy: cy + far - 0.9mm, circle(radius: 0.9mm, stroke: 0.7pt + cc))
    place(top + left, dx: cx - s / 2 - bend - 0.9mm, dy: cy + o - 0.9mm, circle(radius: 0.9mm, fill: cc))
    // to the right
    place(top + left, line(start: (cx + s / 2, cy + o), end: (w + 5mm, cy + o), stroke: 0.7pt + c))
    // up and down
    place(top + left, curve(stroke: 0.7pt + c,
      curve.move((cx + o, cy - s / 2)), curve.line((cx + o, cy - s / 2 - 10mm - 2mm * calc.abs(k))),
      curve.line((cx + o * 1.8, cy - s / 2 - 10mm - 2mm * calc.abs(k) - calc.abs(o * 0.8))),
      curve.line((cx + o * 1.8, -5mm))))
    place(top + left, curve(stroke: 0.7pt + c,
      curve.move((cx + o, cy + s / 2)), curve.line((cx + o, cy + s / 2 + 12mm + 2mm * calc.abs(k)))))
    place(top + left, dx: cx + o - 0.9mm, dy: cy + s / 2 + 12mm + 2mm * calc.abs(k) - 0.9mm,
      circle(radius: 0.9mm, stroke: 0.7pt + cc))
  }
  place(top + left, dx: cx - s / 2, dy: cy - s / 2,
    rect(width: s, height: s, radius: 2mm, fill: rgb("#0F3357"), stroke: 1pt + rgb("#FFFFFF").transparentize(60%)))
  place(top + left, dx: cx - s / 2 + 4mm, dy: cy - s / 2 + 4mm, circle(radius: 1.3mm, fill: amber))
  // the signal inside the chip: impacts of a damaged bearing
  let n = 170
  let pts = range(n).map(i => {
    let t = i / n
    let p = calc.rem(t * 4.0, 1.0)
    let y = calc.exp(-p * 7) * calc.sin(p * 44) * 9 + calc.sin(t * 60) * 0.35
    (cx - s / 2 + 5mm + (s - 10mm) * t, cy - y * 1mm)
  })
  place(top + left, curve(stroke: (paint: amber, thickness: 1.1pt, join: "round"),
    curve.move(pts.at(0)), ..pts.slice(1).map(p => curve.line(p))))
})

// ---- Document ---------------------------------------------------------------

#let manual(
  title: "", subtitle: "", kind: "", number: "", revision: "1", date: datetime(year: 2026, month: 12, day: 29),
  summary: (), features: (), keywords: (), body,
) = {
  let month = date.display("[month repr:long] [year]")
  set document(title: title + " – " + kind, author: "Syed Waqar Ul Haq", keywords: keywords, date: date)
  set text(font: sans, size: 10pt, fill: ink, lang: "en", hyphenate: false)
  set par(leading: 0.62em, spacing: 0.95em, justify: false)

  // Cover
  page(paper: "a4", margin: 0mm, header: none, footer: none, {
    place(top + left, rect(width: 100%, height: 172mm, fill: navy))
    place(top + left, cover-art(210mm, 172mm))
    place(top + left, dx: 20mm, dy: 20mm, text(fill: white, size: 10.5pt, weight: "medium", tracking: 0.4pt)[Machine Condition Monitor])
    place(top + left, dx: 20mm, dy: 98mm, box(width: 168mm, {
      rect(width: 22mm, height: 1.6mm, fill: amber)
      v(4mm)
      text(fill: white, size: 30pt, weight: "bold", kind)
      v(3.5mm, weak: true)
      text(fill: rgb("#C9DCEC"), size: 14pt, subtitle)
    }))
    place(top + left, dy: 172mm, rect(width: 100%, height: 1.6mm, fill: amber))
    place(top + left, dx: 20mm, dy: 184mm, box(width: 96mm, {
      text(size: 11pt, weight: "bold", fill: navy)[Contents at a glance]
      v(1mm)
      set text(size: 9.5pt)
      set list(marker: text(fill: blue)[•], spacing: 0.62em)
      list(..features)
    }))
    place(top + left, dx: 126mm, dy: 184mm, box(width: 64mm, {
      set text(size: 8.5pt)
      table(columns: (23mm, 1fr), stroke: none, inset: (x: 2.2mm, y: 1.75mm),
        fill: (_, y) => if y == 0 { navy } else if calc.odd(y) { sky } else { white },
        table.cell(colspan: 2, text(fill: white, weight: "bold")[Document summary]),
        ..summary.map(((k, v)) => (text(fill: muted, k), text(weight: "medium", v))).flatten())
    }))
    place(bottom + left, dx: 20mm, dy: -13mm, box(width: 170mm, {
      line(length: 100%, stroke: 0.5pt + line-gray)
      v(1.5mm, weak: true)
      set text(size: 8.5pt, fill: muted)
      grid(columns: (1fr, auto, 1fr), [#month], [#number Rev #revision],
        align(right)[Syed Waqar Ul Haq])
    }))
  })

  // Pages
  set page(paper: "a4", margin: (top: 27mm, bottom: 23mm, x: 22mm),
    header: context {
      let here-page = here().page()
      let after = query(heading.where(level: 1)).filter(h => h.location().page() == here-page)
      let before = query(heading.where(level: 1)).filter(h => h.location().page() < here-page)
      let chapter = if after.len() > 0 { after.first().body } else if before.len() > 0 { before.last().body } else { [] }
      set text(size: 8.5pt, fill: muted)
      grid(columns: (1fr, auto), text(weight: "medium", fill: navy, chapter), number)
      v(1.4mm, weak: true)
      grid(columns: (22mm, 1fr), rect(width: 100%, height: 0.8mm, fill: amber), rect(width: 100%, height: 0.8mm, fill: navy))
    },
    footer: context {
      set text(size: 8.5pt, fill: muted)
      line(length: 100%, stroke: 0.5pt + line-gray)
      v(1.5mm, weak: true)
      grid(columns: (1fr, auto, 1fr), [#month], [#number Rev #revision],
        align(right, text(weight: "medium", fill: navy)[#counter(page).get().first()/#counter(page).final().first()]))
    })
  counter(page).update(2)

  set heading(numbering: "1.1.1")
  show heading: set text(fill: navy)
  show heading.where(level: 1): it => {
    pagebreak(weak: true)
    v(2mm)
    if it.numbering != none {
      grid(columns: (auto, 1fr), column-gutter: 5mm, align: bottom,
        text(size: 26pt, weight: "bold", fill: blue, counter(heading).display(it.numbering)),
        text(size: 19pt, weight: "bold", it.body))
    } else { text(size: 19pt, weight: "bold", it.body) }
    v(1.5mm, weak: true)
    line(length: 100%, stroke: 0.7pt + line-gray)
    v(4mm, weak: true)
  }
  show heading.where(level: 2): it => block(above: 7mm, below: 3mm, sticky: true,
    text(size: 13.5pt, weight: "bold", {
      if it.numbering != none { text(fill: blue, counter(heading).display(it.numbering)); h(3.2mm) }
      it.body
    }))
  show heading.where(level: 3): it => block(above: 5mm, below: 2.4mm, sticky: true,
    text(size: 11pt, weight: "bold", {
      if it.numbering != none { text(fill: blue, counter(heading).display(it.numbering)); h(3.2mm) }
      it.body
    }))

  set raw(theme: none)
  show raw: set text(font: mono, size: 8.6pt)
  show raw.where(block: true): it => block(width: 100%, fill: mist, inset: (x: 3.5mm, y: 2.8mm),
    stroke: (left: 1.6pt + blue), breakable: false, above: 3.5mm, below: 4mm, { set par(leading: 0.55em); it })
  show raw.where(block: false): it => text(fill: rgb("#123C5E"), it)
  show link: it => if type(it.dest) == str { text(fill: blue, it) } else { it }

  set list(marker: text(fill: blue)[•], indent: 1.5mm, body-indent: 2.2mm, spacing: 0.75em)
  set enum(indent: 1.5mm, body-indent: 2.2mm, spacing: 0.75em, numbering: n => text(fill: blue, weight: "bold")[#n.])

  set figure(gap: 2.6mm)
  show figure: set block(above: 5mm, below: 5.5mm)
  show figure.where(kind: table): set figure.caption(position: top)
  show figure.where(kind: table): set block(breakable: true)
  show figure.caption: it => block(width: 100%, sticky: it.kind == table, align(left,
    text(size: 9pt)[#text(weight: "bold", fill: navy)[#it.supplement #context it.counter.display(it.numbering).] #it.body]))

  show outline.entry: set text(size: 9.5pt)
  body
}

// Text in the caption only, not in the list of figures
#let in-list = state("in-list", false)
#let detail(body) = context if not in-list.get() { body }

// ---- Lists at the beginning ---------------------------------------------------

#let front-lists(cols: 2) = {
  let head(t) = heading(level: 1, numbering: none, outlined: false, t)
  head[Contents]
  {
    set text(size: 9pt)
    show outline.entry: set text(size: 9pt)
    show outline.entry.where(level: 1): it => { v(2.8mm, weak: true); strong(it) }
    columns(cols, gutter: 9mm, outline(title: none, depth: 2, indent: 4mm))
  }
  head[Tables and figures]
  {
    in-list.update(true)
    show outline.entry: set text(size: 9pt)
    let part(t) = block(below: 3mm, text(weight: "bold", fill: navy, size: 11pt, t))
    grid(columns: (1fr, 1fr), column-gutter: 9mm,
      { part[Tables]; outline(title: none, target: figure.where(kind: table)) },
      { part[Figures]; outline(title: none, target: figure.where(kind: image)) })
    in-list.update(false)
  }
}

// ---- Tables -----------------------------------------------------------------

#let tbl(columns, header, ..rows, caption: none, size: 8.8pt, align: left, label: none) = {
  let t = {
    set text(size: size)
    // Long names may be broken after an underscore or a slash.
    show raw: it => {
      show "_": "_" + sym.zws
      show "/": "/" + sym.zws
      it
    }
    show math.equation: set std.align(left)
    set par(leading: 0.52em, spacing: 0.55em)
    set list(spacing: 0.5em, indent: 0mm, body-indent: 1.5mm)
    table(columns: columns, align: align + horizon, stroke: none, inset: (x: 2.2mm, y: 1.7mm),
      fill: (_, y) => if y == 0 { navy } else if calc.even(y) { mist } else { white },
      table.header(..header.map(h => text(fill: white, weight: "bold", h))),
      table.hline(stroke: 0.6pt + navy),
      ..rows.pos().flatten(),
      table.hline(stroke: 0.6pt + navy))
  }
  let short = rows.pos().flatten().len() / columns.len() <= 14
  let f = if caption == none { block(above: 4mm, below: 5mm, breakable: not short, t) } else {
    figure(kind: table, supplement: [Table], caption: caption, block(breakable: not short, t))
  }
  if label == none { f } else { [#f#label] }
}

#let fig(body, caption, label: none) = {
  let f = figure(kind: image, supplement: [Figure], caption: caption,
    block(width: 100%, inset: (x: 2mm, y: 3mm), stroke: 0.6pt + line-gray, radius: 1mm, align(center, body)))
  if label == none { f } else { [#f#label] }
}

// ---- Notes ------------------------------------------------------------------

#let callout(name, color, tint, mark, body) = block(width: 100%, above: 4mm, below: 4.5mm, breakable: false,
  fill: tint, stroke: (left: 2.2pt + color), inset: (x: 3.5mm, y: 2.8mm),
  grid(columns: (7mm, 1fr), column-gutter: 2.5mm, mark, {
    set text(size: 9.4pt)
    text(weight: "bold", fill: color, name + ": ")
    body
  }))

#let sign(color, char) = box(width: 6.4mm, height: 5.8mm, {
  place(top + left, polygon(fill: color, stroke: (paint: color, thickness: 0.8pt, join: "round"), (3.2mm, 0.3mm), (6.2mm, 5.5mm), (0.2mm, 5.5mm)))
  place(top + center, dy: 1.75mm, text(size: 9pt, weight: "bold", fill: white, char))
})
#let disc(color, char) = box(width: 5.6mm, height: 5.6mm, fill: color, radius: 50%, align(center + horizon, text(size: 9pt, weight: "bold", fill: white, char)))

#let note(body) = callout("Note", blue, sky, disc(blue, "i"), body)
#let caution(body) = callout("Caution", orange, rgb("#FDF2E9"), sign(orange, "!"), body)
#let warning(body) = callout("Warning", red, rgb("#FBECEB"), sign(red, "!"), body)

// ---- Message layouts, drawn like the registers of a reference manual ----------
// words: ((offset, ((name, high, low), ...)), ...)

#let layout-32(caption, words) = figure(kind: image, supplement: [Figure], caption: caption, {
  set text(size: 8pt, stretch: 75%)
  let w = 4.55mm
  block(width: 100%, inset: (x: 1mm, y: 2.5mm), stroke: 0.6pt + line-gray, radius: 1mm, align(center, grid(columns: (13mm, 32 * w), row-gutter: 1.6mm,
    ..words.map(((offset, fields)) => (
      align(left + bottom, box(height: 11mm, align(horizon, text(fill: muted, font: mono, size: 7.6pt, offset)))),
      grid(columns: fields.map(f => (f.at(1) - f.at(2) + 1) * w), row-gutter: 0.6mm,
        ..fields.map(f => {
          let n = f.at(1) - f.at(2) + 1
          set text(size: 7pt, fill: muted)
          if n == 1 { align(center, str(f.at(1))) } else { grid(columns: (1fr, 1fr), align(left, h(0.7mm) + str(f.at(1))), align(right, str(f.at(2)) + h(0.7mm))) }
        }),
        ..fields.map(f => rect(width: 100%, height: 7.2mm, inset: 0.6mm, stroke: 0.6pt + navy,
          fill: if f.at(0) in ("reserved", "0") { mist } else { sky },
          align(center + horizon, if f.at(0) in ("reserved", "0") { text(fill: muted, style: "italic", f.at(0)) } else { text(weight: "medium", f.at(0)) })))),
    )).flatten())))
})

// ---- Decision records ---------------------------------------------------------

#let decision(id, title, context_, choice, alternatives, consequences) = {
  let row(name, body) = (text(weight: "bold", fill: navy, size: 8.8pt, name), { set text(size: 9.2pt); body })
  block(width: 100%, breakable: false, above: 5mm, below: 5mm, stroke: 0.6pt + line-gray, radius: 1mm, clip: true, {
    block(width: 100%, fill: navy, inset: (x: 3mm, y: 2.1mm), below: 0mm,
      grid(columns: (17mm, 1fr), text(fill: amber, weight: "bold", id), text(fill: white, weight: "bold", title)))
    block(width: 100%, inset: (x: 3mm, y: 2.8mm), above: 0mm, {
      set par(leading: 0.55em, spacing: 0.6em)
      set list(spacing: 0.55em, indent: 0mm, body-indent: 1.6mm)
      grid(columns: (24mm, 1fr), row-gutter: 2.6mm, column-gutter: 2mm,
        ..row([Problem], context_), ..row([Decision], choice), ..row([Alternatives], alternatives), ..row([Consequences], consequences))
    })
  })
}

// ---- Block diagrams, coordinates in millimetres --------------------------------

#let canvas(w, h, ..items) = box(width: w * 1mm, height: h * 1mm, for i in items.pos() { i })
#let nd(x, y, w, h, body, fill: sky, stroke: 0.7pt + blue, size: 8pt, color: ink, weight: "regular", radius: 0.8mm, at: center + horizon) = place(top + left,
  dx: x * 1mm, dy: y * 1mm, box(width: w * 1mm, height: h * 1mm, fill: fill, stroke: stroke, radius: radius, inset: 1mm,
    align(at, { set par(leading: 0.42em, spacing: 0.45em); text(size: size, fill: color, weight: weight, body) })))
#let zone(x, y, w, h, title, fill: mist) = {
  place(top + left, dx: x * 1mm, dy: y * 1mm, rect(width: w * 1mm, height: h * 1mm, fill: fill, stroke: (paint: line-gray, thickness: 0.7pt), radius: 1.2mm))
  place(top + left, dx: (x + 2) * 1mm, dy: (y + 1.7) * 1mm, text(size: 8pt, weight: "bold", fill: navy, title))
}
#let lbl(x, y, w, body, size: 7.6pt, color: muted, at: center) = place(top + left, dx: x * 1mm, dy: y * 1mm,
  box(width: w * 1mm, align(at, { set par(leading: 0.4em); text(size: size, fill: color, body) })))
#let ar(..pts, color: navy, dash: none, both: false, head: true, width: 0.9pt) = {
  let p = pts.pos().map(q => (q.at(0) * 1mm, q.at(1) * 1mm))
  let tip(a, b) = {
    let ang = calc.atan2((b.at(0) - a.at(0)) / 1mm, (b.at(1) - a.at(1)) / 1mm)
    let q(d, s) = (b.at(0) - d * calc.cos(ang) + s * calc.sin(ang), b.at(1) - d * calc.sin(ang) - s * calc.cos(ang))
    place(top + left, polygon(fill: color, b, q(2.1mm, 0.85mm), q(2.1mm, -0.85mm)))
  }
  place(top + left, curve(stroke: (paint: color, thickness: width, dash: dash), curve.move(p.at(0)), ..p.slice(1).map(q => curve.line(q))))
  if head { tip(p.at(-2), p.at(-1)) }
  if both { tip(p.at(1), p.at(0)) }
}

#let ok = text(fill: rgb("#1E7B45"), weight: "bold")[Passed]
#let site = text(fill: blue, weight: "bold")[On site]

// ---- Sequence diagrams ----------------------------------------------------------
// steps: (from, to, text), or (at, none, text) for work of one participant

#let sequence(names, steps, w: 160, first: 22, gap: 8.2) = {
  let x(i) = first + i * (w - 2 * first) / (names.len() - 1)
  let h = 15 + gap * steps.len()
  canvas(w, h,
    ..names.enumerate().map(((i, n)) => { nd(x(i) - 17, 0, 34, 8, n, fill: navy, stroke: none, color: white, weight: "bold") }),
    ..names.enumerate().map(((i, n)) => { place(top + left, line(start: (x(i) * 1mm, 8mm), end: (x(i) * 1mm, h * 1mm), stroke: (paint: line-gray, thickness: 0.8pt, dash: "dashed"))) }),
    ..steps.enumerate().map(((i, s)) => {
      let y = 15 + gap * i
      if s.at(1) == none {
        nd(x(s.at(0)) - 21, y - 4.2, 42, 6, s.at(2), fill: white, stroke: 0.6pt + blue, size: 7.6pt)
      } else {
        let a = x(s.at(0))
        let b = x(s.at(1))
        ar((a, y), (b, y))
        lbl(calc.min(a, b) + 1, y - 3.7, calc.abs(b - a) - 2, s.at(2), color: ink)
      }
    }))
}

#let legal = {
  set text(size: 9pt)
  [This document belongs to an independent open-source project by Syed Waqar Ul Haq. The kernel driver and its tests are licensed under GPL-2.0-only, all other parts under the MIT License. Software and documentation are provided "as is", without warranty of any kind.

  Raspberry Pi is a trademark of Raspberry Pi Ltd. Arm and Cortex are trademarks of Arm Limited. Debian is a registered trademark of Software in the Public Interest, Inc. Linux is a trademark of Linus Torvalds. Yocto Project is a trademark of The Linux Foundation. The project is not affiliated with or endorsed by these companies. All other names belong to their owners.]
}
