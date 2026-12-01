import QtQuick

// Port of Soffa's 3-beat poof() cloud burst for deleting conversations:
// white-hot flash + color-sampled 3D-lit lumpy smoke cloud + 14 edge wisps
// that burst out in ~0.12s with overshoot, then drift outward & upward,
// curling, growing, greying, and thinning out over 1.3s.
Item {
    id: root
    enabled: false
    visible: anim.running

    property real elapsedMs: 0
    property real durationMs: 1300
    property real cx: 0
    property real cy: 0
    property real hw: 0
    property real hh: 0
    property var lumps: []
    property var wisps: []
    property bool goneFired: false
    property var onGoneFn: null

    signal finished()

    function rnd(a, b) {
        return a + Math.random() * (b - a)
    }

    function grey(c, k) {
        const m = (c[0] + c[1] + c[2]) / 3
        return [
            Math.round(c[0] + (m * 0.9 - c[0]) * k),
            Math.round(c[1] + (m * 0.9 - c[1]) * k),
            Math.round(c[2] + (m * 0.9 - c[2]) * k)
        ]
    }

    function trigger(rx, ry, rw, rh, palette, onGone) {
        if (goneFired === false && onGoneFn) {
            const prev = onGoneFn
            onGoneFn = null
            prev()
        }
        if (rw <= 0 || rh <= 0) {
            if (onGone) onGone()
            return
        }

        const fallback = [[214, 190, 160], [168, 120, 96], [120, 112, 128]]
        let cols = (palette && palette.length > 0) ? palette : fallback

        const pad = Math.max(rw, rh) * 0.65 + 48
        canvas.x = Math.round(rx - pad)
        canvas.y = Math.round(ry - pad)
        canvas.width = Math.round(rw + pad * 2)
        canvas.height = Math.round(rh + pad * 2)

        cx = canvas.width / 2
        cy = canvas.height / 2
        hw = rw / 2
        hh = rh / 2

        const nextLumps = []
        const nx = Math.max(3, Math.round(rw / 34))
        const ny = Math.max(2, Math.round(rh / 34))
        for (let i = 0; i < nx; i++) {
            for (let j = 0; j < ny; j++) {
                const x0 = cx + ((i + 0.5) / nx - 0.5) * rw * 0.95 + rnd(-6, 6)
                const y0 = cy + ((j + 0.5) / ny - 0.5) * rh * 0.95 + rnd(-6, 6)
                const ang = Math.atan2(y0 - cy, x0 - cx) + rnd(-0.5, 0.5)
                nextLumps.push({
                    x0: x0,
                    y0: y0,
                    ang: ang,
                    sp: rnd(18, 46),
                    up: rnd(14, 34),
                    r0: Math.min(hw, hh) * rnd(0.7, 1.0),
                    col: cols[Math.floor(Math.random() * cols.length)],
                    ph: rnd(0, 6.2832),
                    curl: rnd(-1, 1)
                })
            }
        }

        const nextWisps = []
        for (let k = 0; k < 14; k++) {
            const side = Math.floor(rnd(0, 4))
            const s = rnd(-1, 1)
            const x0 = side < 2 ? cx + s * hw : cx + (side === 2 ? -hw : hw)
            const y0 = side < 2 ? cy + (side ? hh : -hh) : cy + s * hh
            const ang = Math.atan2(y0 - cy, x0 - cx) + rnd(-0.4, 0.4)
            nextWisps.push({
                x0: x0,
                y0: y0,
                ang: ang,
                sp: rnd(90, 190),
                r: rnd(1.2, 2.6),
                col: cols[Math.floor(Math.random() * cols.length)]
            })
        }

        lumps = nextLumps
        wisps = nextWisps
        elapsedMs = 0
        goneFired = false
        onGoneFn = onGone || null
        anim.start()
        canvas.requestPaint()
    }

    FrameAnimation {
        id: anim
        running: false
        onTriggered: {
            root.elapsedMs += frameTime * 1000
            if (!root.goneFired && root.elapsedMs > 300) {
                root.goneFired = true
                if (root.onGoneFn) {
                    const fn = root.onGoneFn
                    root.onGoneFn = null
                    fn()
                }
            }
            if (root.elapsedMs >= root.durationMs) {
                stop()
                if (!root.goneFired && root.onGoneFn) {
                    root.goneFired = true
                    const fn = root.onGoneFn
                    root.onGoneFn = null
                    fn()
                }
                root.finished()
                return
            }
            canvas.requestPaint()
        }
    }

    Canvas {
        id: canvas
        renderStrategy: Canvas.Cooperative

        onPaint: {
            const g = getContext("2d")
            if (!g)
                return
            const W = width
            const H = height
            g.clearRect(0, 0, W, H)

            const t = Math.max(0, root.elapsedMs) / 1000.0
            const u = Math.min(1.0, Math.max(0.0, root.elapsedMs) / root.durationMs)

            // Burst to full size in ~0.12s with subtle spring overshoot, then slow billow
            const burst = t < 0.12
                ? 1.0 - Math.pow(1.0 - t / 0.12, 3)
                : 1.0 + 0.08 * Math.exp(-(t - 0.12) * 9.0) * Math.cos((t - 0.12) * 18.0)

            // White-hot core flash for the first 110ms
            if (t < 0.11) {
                const a = 1.0 - t / 0.11
                const wg = g.createRadialGradient(root.cx, root.cy, 0, root.cx, root.cy, Math.max(root.hw, root.hh) * 0.9)
                wg.addColorStop(0, "rgba(255,252,245," + (0.95 * a) + ")")
                wg.addColorStop(1, "rgba(255,252,245,0)")
                g.fillStyle = wg
                g.fillRect(0, 0, W, H)
            }

            // Soft 3D-lit smoke lumps: burst out, drift outward & up, curl, grow, grey & thin
            const ls = root.lumps
            for (let i = 0; i < ls.length; i++) {
                const L = ls[i]
                const drift = Math.max(0, t - 0.08)
                const x = L.x0 + Math.cos(L.ang) * L.sp * drift * 1.6 + Math.sin(drift * 2.4 + L.ph) * 7.0 * L.curl
                const y = L.y0 + Math.sin(L.ang) * L.sp * drift * 1.2 - L.up * drift * drift * 1.6
                const rad = Math.max(1, L.r0 * burst * (1.0 + drift * 0.9))
                const a = Math.max(0, u < 0.25 ? 0.9 : 0.9 * (1.0 - (u - 0.25) / 0.75))
                if (a <= 0.005)
                    continue
                const c = root.grey(L.col, Math.min(1.0, u * 1.3))
                const rHi = Math.min(255, c[0] + 34)
                const gHi = Math.min(255, c[1] + 34)
                const bHi = Math.min(255, c[2] + 34)
                const rLo = Math.round(c[0] * 0.7)
                const gLo = Math.round(c[1] * 0.7)
                const bLo = Math.round(c[2] * 0.7)

                const lg = g.createRadialGradient(x - rad * 0.25, y - rad * 0.3, rad * 0.1, x, y, rad)
                lg.addColorStop(0, "rgba(" + rHi + "," + gHi + "," + bHi + "," + (a * 0.75) + ")")
                lg.addColorStop(0.45, "rgba(" + c[0] + "," + c[1] + "," + c[2] + "," + (a * 0.5) + ")")
                lg.addColorStop(1, "rgba(" + rLo + "," + gLo + "," + bLo + ",0)")
                g.fillStyle = lg
                g.beginPath()
                g.arc(x, y, rad, 0, 6.2832)
                g.fill()
            }

            // Wisps & flecks flung off the edges
            const ws = root.wisps
            for (let j = 0; j < ws.length; j++) {
                const w = ws[j]
                const d = w.sp * t * (1.0 - Math.min(1.0, t) * 0.45)
                const a = Math.max(0, 1.0 - t / 0.75)
                if (a <= 0.005)
                    continue
                const wr = Math.max(0.4, w.r * (1.0 - t * 0.5))
                g.fillStyle = "rgba(" + w.col[0] + "," + w.col[1] + "," + w.col[2] + "," + a + ")"
                g.beginPath()
                g.arc(w.x0 + Math.cos(w.ang) * d, w.y0 + Math.sin(w.ang) * d - 20.0 * t * t, wr, 0, 6.2832)
                g.fill()
            }
        }
    }
}
