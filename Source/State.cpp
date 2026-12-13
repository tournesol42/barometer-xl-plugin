#include "State.h"

namespace bxlstate {
using juce::var;
static var arr(const double* a, int n) { juce::Array<var> r; for (int i = 0; i < n; i++) r.add(a[i]); return r; }
static var arrI(const int* a, int n) { juce::Array<var> r; for (int i = 0; i < n; i++) r.add(a[i]); return r; }
static var arrB(const bool* a, int n) { juce::Array<var> r; for (int i = 0; i < n; i++) r.add(a[i]); return r; }
static void getArr(const var& v, double* a, int n) { if (auto* x = v.getArray()) for (int i = 0; i < n && i < x->size(); i++) a[i] = (double)(*x)[i]; }
static void getArrI(const var& v, int* a, int n) { if (auto* x = v.getArray()) for (int i = 0; i < n && i < x->size(); i++) a[i] = (int)(*x)[i]; }
static void getArrB(const var& v, bool* a, int n) { if (auto* x = v.getArray()) for (int i = 0; i < n && i < x->size(); i++) a[i] = (bool)(*x)[i]; }
static juce::DynamicObject::Ptr obj() { return new juce::DynamicObject(); }

static var otisVar(const bxl::OtisState& o) {
    auto x = obj();
    x->setProperty("sp", arr(o.sp, 2)); x->setProperty("raw", arr(o.raw, 2)); x->setProperty("flip", arrB(o.flip, 2)); x->setProperty("mul", arr(o.mul, 2));
    x->setProperty("lock", o.lock); x->setProperty("slew", o.slew); x->setProperty("notes", arrB(o.notes, 12));
    return var(x.get());
}
static void otisGet(const var& v, bxl::OtisState& o) {
    if (!v.isObject()) return;
    getArr(v["sp"], o.sp, 2); getArr(v["raw"], o.raw, 2); getArrB(v["flip"], o.flip, 2); getArr(v["mul"], o.mul, 2);
    o.lock = v.getProperty("lock", o.lock); o.slew = v.getProperty("slew", o.slew); getArrB(v["notes"], o.notes, 12);
}

static var trigGet(const bxl::TrigSeq& t) {
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty("on", t.on); o->setProperty("dir", t.dir); o->setProperty("ch", t.ch); o->setProperty("pos", t.pos);
    return var(o.get());
}
static void trigPut(const var& x, bxl::TrigSeq& t) {
    t.held = 0;
    if (!x.isObject()) return;                                   // sets saved before v3: sequencers off
    t.on = x["on"]; t.dir = juce::jlimit(0, 2, (int)x["dir"]); t.ch = juce::jlimit(0, 15, (int)x["ch"]); t.pos = juce::jlimit(-1, 19, (int)x.getProperty("pos", -1));
}
var capture(const bxl::Controller& c, bool monOn, double monLvl) {
    auto root = obj();
    root->setProperty("version", kVersion);
    root->setProperty("mode", (int)c.mode); root->setProperty("quant", c.mode == bxl::MODE_CLOCK ? c.quantBeforeClock() : c.quant);
    root->setProperty("monOn", monOn); root->setProperty("monLvl", monLvl); root->setProperty("pgSeed", c.pgSeed);
    juce::Array<var> lanes;
    for (const auto& vo : c.vc) {
        auto x = obj();
        x->setProperty("params", arr(vo.params, bxl::NUM_PARAMS));
        x->setProperty("loop", juce::Array<var>{ vo.loopS, vo.loopE }); x->setProperty("home", arr(vo.home, 2));
        x->setProperty("loopBars", vo.loopBars); x->setProperty("homeBars", vo.homeBars);
        { // CLOCK: save the base speed, not the speed HALF/DBL or PITCH L/R happen to give right now (CLOCK resets those on load)
            const double r0 = vo.ck.r0;
            if (c.mode == bxl::MODE_CLOCK) x->setProperty("hr", juce::Array<var>{ r0, r0 }); else x->setProperty("hr", arr(vo.hr, 2)); } x->setProperty("bpos", vo.bpos); x->setProperty("div", vo.div); x->setProperty("envOn", vo.envOn);
        x->setProperty("armed", vo.armed); x->setProperty("pressure", vo.pressure); x->setProperty("trig", trigGet(vo.trig)); x->setProperty("on", vo.on); x->setProperty("pan", juce::Array<var>{ vo.panPos, vo.panSpread }); x->setProperty("oct", vo.oct); x->setProperty("exT", (int)vo.exTape); x->setProperty("exC", (int)vo.exClock);
        auto ck = obj(); ck->setProperty("nv", vo.ck.nv); ck->setProperty("dot", vo.ck.dot); ck->setProperty("tri", vo.ck.tri);
        ck->setProperty("qi", vo.ck.qi); ck->setProperty("glide", vo.ck.glide); x->setProperty("ck", var(ck.get()));
        auto g = obj(); const auto& gs = vo.gs;
        g->setProperty("quant", gs.quant); g->setProperty("play", gs.play); g->setProperty("len", gs.len); g->setProperty("lenT", gs.lenT);
        juce::Array<var> ev;
        for (int i = 0; i < gs.nev; i++) { const auto& e = gs.ev[(size_t)i]; auto o = obj();
            o->setProperty("k", (int)e.a.k); o->setProperty("up", e.a.up); o->setProperty("r", e.a.r); o->setProperty("t", e.t); o->setProperty("tk", e.tk);
            if (e.a.k == bxl::LOOP_K) { o->setProperty("ls", e.a.ls); o->setProperty("le", e.a.le); }
            ev.add(var(o.get())); }
        g->setProperty("ev", ev); x->setProperty("gest", var(g.get()));
        lanes.add(var(x.get()));
    }
    root->setProperty("lanes", lanes);
    const auto& d = c.dly; auto D = obj();
    D->setProperty("div", arrI(d.div, 2)); D->setProperty("fb", arr(d.fb, 2)); D->setProperty("link", d.link); D->setProperty("fbOff", d.fbOff);
    D->setProperty("flt", d.flt); D->setProperty("sends", arr(d.sends, 4)); D->setProperty("glide", d.glide); D->setProperty("free", d.free);
    D->setProperty("ft", arr(d.ft, 2)); D->setProperty("cur", d.cur); D->setProperty("otis", otisVar(d.o));
    juce::Array<var> snaps;
    for (const auto& sn : d.snaps) {
        if (!sn.used) { snaps.add(var()); continue; }
        auto x = obj();
        x->setProperty("div", arrI(sn.div, 2)); x->setProperty("fb", arr(sn.fb, 2)); x->setProperty("link", sn.link); x->setProperty("flt", sn.flt);
        x->setProperty("sends", arr(sn.sends, 4)); x->setProperty("free", sn.free); x->setProperty("ft", arr(sn.ft, 2)); x->setProperty("otis", otisVar(sn.o));
        snaps.add(var(x.get()));
    }
    D->setProperty("snaps", snaps);
    auto G = obj(); G->setProperty("play", d.gs.play); G->setProperty("lenT", d.gs.lenT);
    juce::Array<var> gev;
    for (int i = 0; i < d.gs.nev; i++) { const auto& e = d.gs.ev[(size_t)i]; auto o = obj();
        o->setProperty("t", e.t); o->setProperty("kind", e.kind); o->setProperty("slot", e.slot); o->setProperty("div", arrI(e.div, 2)); o->setProperty("ft", arr(e.ft, 2)); gev.add(var(o.get())); }
    G->setProperty("ev", gev); D->setProperty("gest", var(G.get()));
    root->setProperty("delay", var(D.get()));
    root->setProperty("dtrig", trigGet(c.dtrig));
    return var(root.get());
}

void apply(bxl::Controller& c, const var& st, bool& monOn, double& monLvl) {
    if (!st.isObject() || (int)st.getProperty("version", 0) < 2) return;   // version 1 (session 1) held nothing worth restoring
    monOn = st.getProperty("monOn", monOn); monLvl = st.getProperty("monLvl", monLvl);
    if (st.hasProperty("pgSeed")) { c.pgSeed = st["pgSeed"]; c.buildCells(); }
    if (c.mode != bxl::MODE_TAPE) c.setMode(bxl::MODE_TAPE);               // leave CLOCK cleanly before restoring
    c.setQuant(st.getProperty("quant", false));
    if (auto* lanes = st["lanes"].getArray())
        for (int v = 0; v < bxl::NV && v < lanes->size(); v++) {
            const var& x = (*lanes)[v]; auto& vo = c.vc[v];
            getArr(x["params"], vo.params, bxl::NUM_PARAMS);
            if (auto* pa = x["pan"].getArray(); pa && pa->size() == 2) { vo.panPos = (*pa)[0]; vo.panSpread = (*pa)[1]; }
            else { vo.panPos = 0.5 * (vo.params[bxl::PR_PANL] + vo.params[bxl::PR_PANR]); vo.panSpread = 0.5 * (vo.params[bxl::PR_PANR] - vo.params[bxl::PR_PANL]); }   // sets from before the PAN fader
            for (int p = 0; p < bxl::NUM_PARAMS; p++) vo.params[p] = juce::jlimit(bxl::PARAMS[p].min, bxl::PARAMS[p].max, vo.params[p]);
            double lp[2] = { vo.loopS, vo.loopE }; getArr(x["loop"], lp, 2); vo.loopS = lp[0]; vo.loopE = lp[1];
            getArr(x["home"], vo.home, 2); vo.loopBars = x.getProperty("loopBars", 0); vo.homeBars = x.getProperty("homeBars", 0);
            getArr(x["hr"], vo.hr, 2); vo.bpos = x.getProperty("bpos", 3); vo.div = juce::jlimit(0, 5, (int)x.getProperty("div", 1));
            trigPut(x["trig"], vo.trig);
            vo.on = x.getProperty("on", true);
            vo.oct = juce::jlimit(-2, 2, (int)x.getProperty("oct", 0));
            vo.exTape = (uint32_t)(int)x.getProperty("exT", 0); vo.exClock = (uint32_t)(int)x.getProperty("exC", 0);
            vo.envOn = x.getProperty("envOn", false); vo.armed = x.getProperty("armed", true); vo.pressure = juce::jlimit(0, 4, (int)x.getProperty("pressure", 2));
            const var& ck = x["ck"];
            if (ck.isObject()) { vo.ck.nv = juce::jlimit(0, 5, (int)ck["nv"]); vo.ck.dot = ck["dot"]; vo.ck.tri = ck["tri"]; vo.ck.qi = juce::jlimit(0, 6, (int)ck["qi"]); vo.ck.glide = juce::jlimit(0, 2, (int)ck["glide"]); }
            const var& g = x["gest"];
            if (g.isObject()) {
                auto& gs = vo.gs; gs.rec = false; gs.dub = false; gs.quant = g["quant"]; gs.play = g["play"]; gs.len = g["len"]; gs.lenT = g["lenT"]; gs.nev = 0;
                if (auto* ev = g["ev"].getArray()) for (const auto& e : *ev) { if (gs.nev >= (int)gs.ev.size()) break;
                    bxl::GestEv ge; ge.a.k = (char)(int)e["k"]; ge.a.up = e["up"]; ge.a.r = e["r"]; ge.t = e["t"]; ge.tk = e["tk"];
                    if (ge.a.k == bxl::LOOP_K) { ge.a.ls = e["ls"]; ge.a.le = e["le"]; }
                    gs.ev[(size_t)gs.nev++] = ge; }
                if (!gs.nev) gs.play = false;
                gs.start = c.nowMs; gs.last = 0; gs.startT = 0;
            }
            vo.tapeEmpty = true; vo.playing = false; vo.rec = false;
        }
    trigPut(st["dtrig"], c.dtrig);
    const var& D = st["delay"];
    if (D.isObject()) {
        auto& d = c.dly;
        getArrI(D["div"], d.div, 2); for (int& x : d.div) x = juce::jlimit(0, bxl::NUM_DLY_DIVS - 1, x);
        getArr(D["fb"], d.fb, 2); d.link = D["link"]; d.fbOff = D["fbOff"]; d.flt = D["flt"]; getArr(D["sends"], d.sends, 4);
        d.glide = D["glide"]; d.free = D["free"]; getArr(D["ft"], d.ft, 2); d.cur = D.getProperty("cur", -1); otisGet(D["otis"], d.o);
        if (auto* sn = D["snaps"].getArray()) for (int i = 0; i < 20 && i < sn->size(); i++) {
            const var& x = (*sn)[i]; auto& s = d.snaps[i]; s.used = x.isObject(); if (!s.used) continue;
            getArrI(x["div"], s.div, 2); getArr(x["fb"], s.fb, 2); s.link = x["link"]; s.flt = x["flt"]; getArr(x["sends"], s.sends, 4);
            s.free = x["free"]; getArr(x["ft"], s.ft, 2); s.o = d.o; otisGet(x["otis"], s.o);
        }
        const var& G = D["gest"];
        if (G.isObject()) {
            auto& gs = d.gs; gs.rec = false; gs.play = G["play"]; gs.lenT = G["lenT"]; gs.nev = 0; gs.playStart = 0;
            if (auto* ev = G["ev"].getArray()) for (const auto& e : *ev) { if (gs.nev >= (int)gs.ev.size()) break;
                bxl::DlyGestEv ge{}; ge.t = e["t"]; ge.kind = e["kind"]; ge.slot = e["slot"]; getArrI(e["div"], ge.div, 2); getArr(e["ft"], ge.ft, 2); gs.ev[(size_t)gs.nev++] = ge; }
            if (!gs.nev) gs.play = false;
        }
    }
    const int mode = juce::jlimit(0, 2, (int)st.getProperty("mode", 0));
    c.pushAll();
    c.setMode((bxl::Mode)mode);   // CLOCK: enterClock forces QUANT on and remembers the saved setting
}
}
