// Copyright 2026 ETF2L Contributors, Dave
//
// The view page: one HTML file with its CSS, its script and its data inline,
// so it opens from disk without a network.
#include <string>

#include "lab/view_data.h"

namespace lab {

namespace {

const char kPageHead[] = R"PAGE(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>)PAGE";

const char kPageStyle[] = R"PAGE(</title>
<style>
* { box-sizing: border-box; }
html, body { margin: 0; height: 100%; overflow: hidden; background: #16181c; color: #d8dade; font: 13px/1.35 system-ui, sans-serif; }
body { display: flex; flex-direction: column; }
#top { display: flex; align-items: center; gap: 10px; padding: 6px 10px; background: #1f2228; border-bottom: 1px solid #2c3038; }
#top button, #top select { background: #2c3038; color: #e8e8e8; border: 1px solid #3c414b; border-radius: 3px; padding: 3px 10px; font: inherit; }
#top button:hover { background: #363b45; }
#clock { font-family: ui-monospace, monospace; min-width: 230px; }
#title { margin-left: auto; color: #9aa0aa; }
#main { flex: 1; display: flex; min-height: 0; }
#mapWrap { flex: 1; position: relative; min-width: 0; }
#map { position: absolute; inset: 0; width: 100%; height: 100%; cursor: grab; }
#map.dragging { cursor: grabbing; }
#banner { position: absolute; left: 10px; top: 8px; pointer-events: none; font-weight: 600; text-shadow: 0 1px 2px #000; }
#banner div { margin-bottom: 2px; }
#hint { position: absolute; right: 10px; bottom: 6px; color: #6c727c; pointer-events: none; }
#side { width: 430px; display: flex; flex-direction: column; border-left: 1px solid #2c3038; background: #1b1e23; min-height: 0; }
#side section { padding: 6px 10px; border-bottom: 1px solid #2c3038; flex: none; }
#onAirSection { max-height: 40%; overflow: auto; }
#side h3 { margin: 0 0 4px; font-size: 12px; text-transform: uppercase; letter-spacing: 0.05em; color: #8a909a; }
#side #shotSection { flex: 1; display: flex; flex-direction: column; min-height: 120px; }
#shotList { flex: 1; overflow: auto; font-family: ui-monospace, monospace; font-size: 11px; }
#shotList table { border-collapse: collapse; width: 100%; }
#shotList td { padding: 1px 4px; white-space: nowrap; }
#shotList tr { cursor: pointer; }
#shotList tr:hover { background: #262a31; }
#shotList tr.current { background: #33405a; }
#shotList tr.ext td { color: #8a909a; }
#shotList tr.diff td:first-child { box-shadow: inset 3px 0 #ff4d4d; }
.onAirTrack { margin-bottom: 6px; }
.onAirTrack .name { font-weight: 600; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.onAirTrack table { border-collapse: collapse; }
.onAirTrack td { padding: 0 8px 0 0; vertical-align: top; }
.onAirTrack td:first-child { color: #8a909a; }
.badge { display: inline-block; padding: 0 6px; border-radius: 3px; font-size: 11px; }
.badge.agree { background: #2f5d3f; }
.badge.differ { background: #7a2b2b; }
#toggles label { margin-right: 10px; white-space: nowrap; display: inline-block; }
#rigToggles { margin-top: 4px; max-height: 92px; overflow: auto; }
#rigToggles button { background: #2c3038; color: #ddd; border: 1px solid #3c414b; border-radius: 3px; font: inherit; font-size: 11px; padding: 0 6px; margin-right: 4px; }
#metricsBox { max-height: 240px; overflow: auto; }
#metrics { margin: 0; font-size: 11px; white-space: pre-wrap; }
#rigMetrics { font-size: 11px; margin-top: 6px; }
#rigMetrics table { border-collapse: collapse; width: 100%; }
#rigMetrics td { padding: 0 6px 0 0; vertical-align: top; font-family: ui-monospace, monospace; }
#rigMetrics td:first-child { color: #8a909a; font-family: inherit; }
#rigMetrics .name { font-weight: 600; margin-top: 2px; }
#legend span { display: inline-block; margin-right: 10px; }
#legend i { display: inline-block; width: 10px; height: 10px; margin-right: 4px; vertical-align: -1px; border-radius: 2px; }
#timeline { width: 100%; display: block; background: #1f2228; border-top: 1px solid #2c3038; cursor: pointer; }
#tabs button { background: none; border: none; color: #8a909a; font: inherit; padding: 0 8px 0 0; cursor: pointer; }
#tabs button.active { color: #fff; text-decoration: underline; }
</style>
</head>
<body>
<div id="top">
<button id="play">Play</button>
<select id="speed"></select>
<span id="clock"></span>
<span id="title"></span>
</div>
<div id="main">
<div id="mapWrap"><canvas id="map"></canvas><div id="banner"></div><div id="hint">drag to pan, wheel to zoom, space plays, arrows seek</div></div>
<div id="side">
<section id="onAirSection"><h3>On air</h3><div id="onAir"></div></section>
<section id="toggles"><h3>Show</h3><div id="layerToggles"></div><div id="rigToggles"></div><div id="legend"></div></section>
<section id="shotSection"><h3>Shots <span id="tabs"></span></h3><div id="shotList"></div></section>
<section><h3>Metrics</h3><div id="metricsBox"><pre id="metrics"></pre><div id="rigMetrics"></div></div></section>
</div>
</div>
<canvas id="timeline"></canvas>
<script type="application/json" id="data">)PAGE";

// Adjacent raw literals of under 16 KB each, which MSVC's limit on a single
// string literal requires; the compiler joins them into one string.
const char kPageScript[] = R"PAGE(</script>
<script>
'use strict';
const D = JSON.parse(document.getElementById('data').textContent);
const TEAM_COLORS = {2: '#e0473f', 3: '#4386e6'};
const TEAM_NAMES = {2: 'RED', 3: 'BLU'};
const CLASS_LETTERS = ['?', 'Sc', 'Sn', 'So', 'D', 'M', 'H', 'P', 'Sp', 'E'];
const CLASS_NAMES = ['?', 'scout', 'sniper', 'soldier', 'demoman', 'medic', 'heavy', 'pyro', 'spy', 'engineer'];
const KIND_COLORS = {first_person: '#d8b14a', rig: '#4fb98a', fixed: '#a56be0'};
const TRACK_COLORS = ['#ffffff', '#ff5ce1'];
const FACT_COLORS = {kill: '#cfcfcf', medic_death: '#ff7a59', uber_deploy: '#55e0ff', captured: '#ffd23f'};
const FACT_NAMES = {kill: 'kill', medic_death: 'medic death', uber_deploy: 'uber', captured: 'capture'};
const RIG_WIDE = 0, RIG_POINT = 102;
const OVER_SPEED_COLOR = '#ff3b3b', OVER_TURN_COLOR = '#ff9f1c', SOLID_COLOR = '#ffb000', HIDDEN_COLOR = '#ff5ce1';
// The bits of a rig sample's marks (column m).
const MARK_SOLID = 2, MARK_BLOCKED = 4, MARK_HIDDEN = 8;
const INTERVAL = D.interval;
const TRAIL_TICKS = Math.round(5 / INTERVAL);
const FACT_SHOW_TICKS = Math.round(3 / INTERVAL);
const PLAYER_GAP_TICKS = 70;
const RIG_GAP_TICKS = 80;
const SPEEDS = [0.25, 0.5, 1, 2, 4, 8, 16, 32];

// ------------------------------------------------------------------ data

// The index of the last value at or before value in a sorted array, -1 for none.
function lastAtOrBefore(values, value) {
	let low = 0, high = values.length;
	while (low < high) {
		const middle = (low + high) >> 1;
		if (values[middle] <= value) low = middle + 1; else high = middle;
	}
	return low - 1;
}

function lerp(a, b, f) { return a + (b - a) * f; }

function lerpAngle(a, b, f) {
	let delta = ((b - a) % 360 + 540) % 360 - 180;
	return a + delta * f;
}

const players = new Map();
for (const player of D.players) players.set(player.client, player);

const tracks = D.tracks.map((track, index) => {
	const shots = track.shots;
	for (let i = 0; i < shots.length; i++) {
		const shot = shots[i];
		let end = shot.bt + Math.round(shot.duration / INTERVAL);
		if (i + 1 < shots.length) end = Math.min(end, shots[i + 1].bt);
		shot.end = Math.max(end, shot.bt);
		shot.index = i;
	}
	const rigs = new Map();
	for (const rig of track.rigs) rigs.set(rig.rig, rig);
	return {name: track.name, metrics: track.metrics, rigRows: track.rigRows, shots, bts: shots.map(s => s.bt), rigs, color: TRACK_COLORS[index]};
});
const comparing = tracks.length > 1;

const facts = D.facts.map(f => ({tick: f[0], kind: f[1], actor: f[2], affected: f[3], point: f[4], team: f[5]}));
const factTicks = facts.map(f => f.tick);

// The last shot started at or before tick, or null.
function shotAt(track, tick) {
	const index = lastAtOrBefore(track.bts, tick);
	return index < 0 ? null : track.shots[index];
}

// The shot on air at tick: started and not past its duration or the next cut.
function onAirAt(track, tick) {
	const shot = shotAt(track, tick);
	return shot && tick < shot.end ? shot : null;
}

function airKey(shot) { return shot ? shot.kind + ':' + shot.target : ''; }

function areIdentical(a, b) {
	return a.kind === b.kind && a.target === b.target && a.target2 === b.target2 && a.rig === b.rig &&
		a.camera === b.camera && a.reason === b.reason && Math.abs(a.duration - b.duration) <= 0.01 + 1e-9 &&
		Math.abs(a.score - b.score) <= 0.5;
}

// Whether the other track starts the identical shot at this shot's broadcast tick.
function hasTwin(shot, other) {
	const index = lastAtOrBefore(other.bts, shot.bt);
	return index >= 0 && other.shots[index].bt === shot.bt && areIdentical(shot, other.shots[index]);
}

// A player's state at tick, interpolated between samples, or null when not sampled near it.
function playerAt(player, tick) {
	const t = player.t;
	const i = lastAtOrBefore(t, tick);
	if (i < 0 || tick - t[i] > PLAYER_GAP_TICKS) return null;
	const state = {client: player.client, x: player.x[i], y: player.y[i], z: player.z[i], team: player.team[i],
		cls: player.cls[i], alive: player.alive[i] === 1, hp: player.hp[i], yaw: player.yaw[i]};
	const j = i + 1;
	if (j < t.length && t[j] - t[i] <= PLAYER_GAP_TICKS && player.alive[i] === 1 && player.alive[j] === 1) {
		const f = (tick - t[i]) / (t[j] - t[i]);
		state.x = lerp(player.x[i], player.x[j], f);
		state.y = lerp(player.y[i], player.y[j], f);
		state.z = lerp(player.z[i], player.z[j], f);
		state.yaw = lerpAngle(player.yaw[i], player.yaw[j], f);
	}
	return state;
}

function clientAt(client, tick) {
	const player = players.get(client);
	return player ? playerAt(player, tick) : null;
}

// A rig's camera at tick, interpolated unless the next sample jumped, or null.
function rigAt(rig, tick) {
	if (!rig) return null;
	const t = rig.t;
	const i = lastAtOrBefore(t, tick);
	if (i < 0 || tick - t[i] > RIG_GAP_TICKS) return null;
	const state = {ox: rig.ox[i], oy: rig.oy[i], oz: rig.oz[i], lx: rig.lx[i], ly: rig.ly[i], lz: rig.lz[i],
		usable: rig.usable[i] === 1};
	const j = i + 1;
	if (j < t.length && t[j] - t[i] <= RIG_GAP_TICKS && rig.jumped[j] !== 1) {
		const f = (tick - t[i]) / (t[j] - t[i]);
		for (const key of ['ox', 'oy', 'oz', 'lx', 'ly', 'lz']) state[key] = lerp(rig[key][i], rig[key][j], f);
	}
	return state;
}

// The planned rigs come after the causal ones, one per type (planned_scene.h).
const PLANNED_RIGS = ['planned follow', 'planned wide', 'planned point', 'rollout', 'jump', 'push'];

function rigName(index) {
	if (index === RIG_WIDE) return 'wide';
	if (index === RIG_POINT) return 'point';
	if (index > RIG_POINT && index - RIG_POINT - 1 < PLANNED_RIGS.length) return PLANNED_RIGS[index - RIG_POINT - 1];
	return 'player ' + index;
}

function describeClient(client, tick) {
	if (!client) return '-';
	const state = clientAt(client, tick);
	if (!state) return 'client ' + client;
	return 'client ' + client + ' (' + (TEAM_NAMES[state.team] || 'team ' + state.team) + ' ' +
		(CLASS_NAMES[state.cls] || state.cls) + (state.alive ? ', ' + state.hp + ' hp' : ', dead') + ')';
}

function formatTime(tick) {
	const seconds = Math.max(0, (tick - D.firstTick) * INTERVAL);
	const minutes = Math.floor(seconds / 60);
	const rest = seconds - minutes * 60;
	return minutes + ':' + (rest < 10 ? '0' : '') + rest.toFixed(1);
}

function escapeHtml(text) {
	return String(text).replace(/[&<>"]/g, c => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'})[c]);
}

// ------------------------------------------------------------------ state

let tick = D.firstTick;
let playing = false;
let speed = 1;
let lastFrameTime = null;
let dirty = true;
let listTrack = 0;
let currentRow = null;
let viewMoved = false;
const layers = {backdrop: !!D.backdrop, density: true, trails: true, facts: true, labels: true};
const shownRigs = new Set();
const view = {cx: (D.bounds[0] + D.bounds[2]) / 2, cy: (D.bounds[1] + D.bounds[3]) / 2, scale: 0};

const mapCanvas = document.getElementById('map');
const mapContext = mapCanvas.getContext('2d');
const timelineCanvas = document.getElementById('timeline');
const timelineContext = timelineCanvas.getContext('2d');

function setTick(value) {
	tick = Math.max(D.firstTick, Math.min(D.lastTick, value));
	dirty = true;
}

// ------------------------------------------------------------------ layers

let backdropImage = null;
if (D.backdrop) {
	backdropImage = new Image();
	backdropImage.onload = () => { dirty = true; };
	backdropImage.src = D.backdrop.png;
}

// Where players walked: alive samples binned on a 32 unit grid.
const density = (() => {
	const cell = 32, margin = 64;
	const minX = D.bounds[0] - margin, maxY = D.bounds[3] + margin;
	const width = Math.ceil((D.bounds[2] - D.bounds[0] + 2 * margin) / cell);
	const height = Math.ceil((D.bounds[3] - D.bounds[1] + 2 * margin) / cell);
	const counts = new Float32Array(width * height);
	let most = 1;
	for (const player of D.players) {
		for (let i = 0; i < player.t.length; i++) {
			if (player.alive[i] !== 1) continue;
			const column = Math.floor((player.x[i] - minX) / cell), row = Math.floor((maxY - player.y[i]) / cell);
			if (column < 0 || row < 0 || column >= width || row >= height) continue;
			const value = ++counts[row * width + column];
			if (value > most) most = value;
		}
	}
	const canvas = document.createElement('canvas');
	canvas.width = width;
	canvas.height = height;
	const context = canvas.getContext('2d');
	const image = context.createImageData(width, height);
	const scale = Math.log(1 + most);
	for (let i = 0; i < counts.length; i++) {
		if (!counts[i]) continue;
		const share = Math.log(1 + counts[i]) / scale;
		image.data[i * 4] = 140;
		image.data[i * 4 + 1] = 200;
		image.data[i * 4 + 2] = 255;
		image.data[i * 4 + 3] = Math.round(40 + 120 * share);
	}
	context.putImageData(image, 0, 0);
	return {canvas, minX, maxY, cell, width, height};
})();

// ------------------------------------------------------------------ map drawing

function toScreen(x, y) {
	const ratio = window.devicePixelRatio || 1;
	return [mapCanvas.width / ratio / 2 + (x - view.cx) * view.scale, mapCanvas.height / ratio / 2 - (y - view.cy) * view.scale];
}

function toWorld(sx, sy) {
	const ratio = window.devicePixelRatio || 1;
	return [view.cx + (sx - mapCanvas.width / ratio / 2) / view.scale, view.cy - (sy - mapCanvas.height / ratio / 2) / view.scale];
}

function fitView() {
	const ratio = window.devicePixelRatio || 1;
	const width = mapCanvas.width / ratio, height = mapCanvas.height / ratio;
	const spanX = Math.max(256, D.bounds[2] - D.bounds[0]), spanY = Math.max(256, D.bounds[3] - D.bounds[1]);
	view.scale = 0.92 * Math.min(width / spanX, height / spanY);
	view.cx = (D.bounds[0] + D.bounds[2]) / 2;
	view.cy = (D.bounds[1] + D.bounds[3]) / 2;
}

function drawGridImage(context, image, minX, maxY, cell, width, height, smooth) {
	const [sx, sy] = toScreen(minX, maxY);
	context.imageSmoothingEnabled = smooth;
	context.drawImage(image, sx, sy, width * cell * view.scale, height * cell * view.scale);
}

// A camera as a body with a lens pointing at its look point and a view line.
function drawCamera(context, camera, color, alpha, size, label) {
	const [sx, sy] = toScreen(camera.ox, camera.oy);
	const [lx, ly] = toScreen(camera.lx, camera.ly);
	const angle = Math.atan2(ly - sy, lx - sx);
	context.save();
	context.globalAlpha = alpha;
	context.strokeStyle = color;
	context.lineWidth = 1.5;
	context.setLineDash([6, 4]);
	context.beginPath();
	context.moveTo(sx, sy);
	context.lineTo(lx, ly);
	context.stroke();
	context.setLineDash([]);
	context.beginPath();
	context.moveTo(lx - 4, ly - 4); context.lineTo(lx + 4, ly + 4);
	context.moveTo(lx - 4, ly + 4); context.lineTo(lx + 4, ly - 4);
	context.stroke();
	context.translate(sx, sy);
	context.rotate(angle);
	context.fillStyle = camera.usable === false ? '#888888' : color;
	context.strokeStyle = '#000000';
	context.lineWidth = 1;
	context.fillRect(-size, -size * 0.6, size * 1.3, size * 1.2);
	context.strokeRect(-size, -size * 0.6, size * 1.3, size * 1.2);
	context.beginPath();
	context.moveTo(size * 0.3, 0);
	context.lineTo(size * 1.1, -size * 0.6);
	context.lineTo(size * 1.1, size * 0.6);
	context.closePath();
	context.fill();
	context.stroke();
	context.restore();
	if (label) {
		context.save();
		context.globalAlpha = alpha;
		context.fillStyle = color;
		context.font = '11px system-ui, sans-serif';
		context.fillText(label, sx + size + 4, sy - size);
		context.restore();
	}
}

// The color of the segment that ends at sample i: over the speed limit, over
// the turn limit, else the track's.
function segmentColor(rig, i, color) {
	if (rig.v[i] > D.limits.speed) return OVER_SPEED_COLOR;
	if (rig.w[i] > D.limits.turn) return OVER_TURN_COLOR;
	return color;
}
)PAGE"
R"PAGE(
// The rig's path from 5 seconds before to 5 seconds after tick with every
// sample: solid behind, dashed ahead, segments over a limit in their color,
// no line across a jump or a gap; marks at samples inside solid or behind a
// blocked path (squares) and with the subject hidden (rings).
function drawTrail(context, rig, color) {
	if (!rig) return;
	const from = lastAtOrBefore(rig.t, tick - TRAIL_TICKS) + 1;
	const to = lastAtOrBefore(rig.t, tick + TRAIL_TICKS);
	const now = lastAtOrBefore(rig.t, tick);
	context.save();
	context.lineWidth = 2;
	let i = from + 1;
	while (i <= to) {
		if (rig.v[i] < 0) { i++; continue; }
		const ahead = i > now + 1;
		const stroke = segmentColor(rig, i, color);
		context.strokeStyle = stroke;
		context.globalAlpha = ahead ? 0.45 : 0.8;
		context.setLineDash(ahead ? [4, 4] : []);
		context.beginPath();
		const [x0, y0] = toScreen(rig.ox[i - 1], rig.oy[i - 1]);
		context.moveTo(x0, y0);
		while (i <= to && rig.v[i] >= 0 && (i > now + 1) === ahead && segmentColor(rig, i, color) === stroke) {
			const [x, y] = toScreen(rig.ox[i], rig.oy[i]);
			context.lineTo(x, y);
			i++;
		}
		context.stroke();
	}
	context.setLineDash([]);
	context.lineWidth = 1.5;
	for (let j = Math.max(0, from); j <= to; j++) {
		const marks = rig.m[j];
		if (!(marks & (MARK_SOLID | MARK_BLOCKED | MARK_HIDDEN))) continue;
		const [x, y] = toScreen(rig.ox[j], rig.oy[j]);
		context.globalAlpha = j > now ? 0.5 : 0.95;
		if (marks & (MARK_SOLID | MARK_BLOCKED)) {
			context.fillStyle = SOLID_COLOR;
			context.fillRect(x - 3, y - 3, 6, 6);
		}
		if (marks & MARK_HIDDEN) {
			context.strokeStyle = HIDDEN_COLOR;
			context.beginPath();
			context.arc(x, y, 6, 0, Math.PI * 2);
			context.stroke();
		}
	}
	context.restore();
}

// A fixed camera: its position and a wedge of its field of view.
function drawFixed(context, shot, color) {
	const [sx, sy] = toScreen(shot.pos[0], shot.pos[1]);
	const length = 600 * view.scale;
	const half = (shot.fov || 90) / 2;
	context.save();
	context.globalAlpha = 0.85;
	context.strokeStyle = color;
	context.fillStyle = color;
	context.lineWidth = 1.5;
	context.beginPath();
	for (const side of [-half, half]) {
		const angle = -(shot.yaw + side) * Math.PI / 180;
		context.moveTo(sx, sy);
		context.lineTo(sx + Math.cos(angle) * length, sy + Math.sin(angle) * length);
	}
	context.stroke();
	context.globalAlpha = 0.12;
	context.beginPath();
	context.moveTo(sx, sy);
	context.arc(sx, sy, length, -(shot.yaw + half) * Math.PI / 180, -(shot.yaw - half) * Math.PI / 180);
	context.closePath();
	context.fill();
	context.restore();
	const ahead = -shot.yaw * Math.PI / 180;
	drawCamera(context, {ox: shot.pos[0], oy: shot.pos[1], lx: shot.pos[0] + Math.cos(ahead) * 100,
		ly: shot.pos[1] - Math.sin(ahead) * 100, usable: true}, color, 1, 9, 'camera ' + shot.camera);
}

function drawPlayer(context, state) {
	const [sx, sy] = toScreen(state.x, state.y);
	const color = TEAM_COLORS[state.team] || '#999999';
	context.save();
	if (!state.alive) {
		context.globalAlpha = 0.55;
		context.strokeStyle = color;
		context.lineWidth = 2;
		context.beginPath();
		context.moveTo(sx - 5, sy - 5); context.lineTo(sx + 5, sy + 5);
		context.moveTo(sx - 5, sy + 5); context.lineTo(sx + 5, sy - 5);
		context.stroke();
		context.restore();
		return;
	}
	const yaw = -state.yaw * Math.PI / 180;
	context.strokeStyle = color;
	context.lineWidth = 2;
	context.beginPath();
	context.moveTo(sx, sy);
	context.lineTo(sx + Math.cos(yaw) * 14, sy + Math.sin(yaw) * 14);
	context.stroke();
	context.fillStyle = color;
	context.strokeStyle = '#000000';
	context.lineWidth = 1;
	context.beginPath();
	context.arc(sx, sy, 8, 0, Math.PI * 2);
	context.fill();
	context.stroke();
	if (layers.labels) {
		context.fillStyle = '#ffffff';
		context.font = 'bold 9px system-ui, sans-serif';
		context.textAlign = 'center';
		context.textBaseline = 'middle';
		context.fillText(CLASS_LETTERS[state.cls] || '?', sx, sy + 0.5);
		context.textAlign = 'left';
		context.textBaseline = 'alphabetic';
		context.fillStyle = '#c0c4cc';
		context.font = '10px system-ui, sans-serif';
		context.fillText(String(state.client), sx + 10, sy + 12);
	}
	context.restore();
}

function drawRing(context, client, color, radius, dashed) {
	const state = clientAt(client, tick);
	if (!state) return;
	const [sx, sy] = toScreen(state.x, state.y);
	context.save();
	context.strokeStyle = color;
	context.lineWidth = 2.5;
	if (dashed) context.setLineDash([4, 3]);
	context.beginPath();
	context.arc(sx, sy, radius, 0, Math.PI * 2);
	context.stroke();
	context.restore();
}

// Facts of the last 3 seconds, fading: at the player they are about, captures as a banner.
function drawFacts(context) {
	const banner = [];
	const last = lastAtOrBefore(factTicks, tick);
	for (let i = last; i >= 0 && facts[i].tick >= tick - FACT_SHOW_TICKS; i--) {
		const fact = facts[i];
		const age = (tick - fact.tick) / FACT_SHOW_TICKS;
		const color = FACT_COLORS[fact.kind];
		if (fact.kind === 'captured') {
			banner.push('<div style="color:' + color + '">' + (TEAM_NAMES[fact.team] || 'team ' + fact.team) +
				' captured point ' + fact.point + '</div>');
			continue;
		}
		const client = fact.kind === 'uber_deploy' ? fact.actor : fact.affected;
		const state = clientAt(client, fact.tick);
		if (!state) continue;
		const [sx, sy] = toScreen(state.x, state.y);
		context.save();
		context.globalAlpha = 1 - age;
		context.strokeStyle = color;
		context.lineWidth = 2;
		context.beginPath();
		context.arc(sx, sy, 12 + 18 * age, 0, Math.PI * 2);
		context.stroke();
		context.fillStyle = color;
		context.font = 'bold 11px system-ui, sans-serif';
		const text = FACT_NAMES[fact.kind] + (fact.kind === 'kill' && fact.actor ? ' by ' + fact.actor : '');
		context.fillText(text, sx + 14, sy - 12);
		context.restore();
	}
	const html = banner.join('');
	const element = document.getElementById('banner');
	if (element.innerHTML !== html) element.innerHTML = html;
}

function drawMap() {
	const ratio = window.devicePixelRatio || 1;
	const context = mapContext;
	context.setTransform(ratio, 0, 0, ratio, 0, 0);
	context.clearRect(0, 0, mapCanvas.width / ratio, mapCanvas.height / ratio);
	if (layers.backdrop && backdropImage && backdropImage.complete) {
		const b = D.backdrop;
		drawGridImage(context, backdropImage, b.minX, b.maxY, b.cell, b.width, b.height, false);
	}
	if (layers.density) {
		drawGridImage(context, density.canvas, density.minX, density.maxY, density.cell, density.width, density.height, true);
	}

	for (const track of tracks) {
		for (const index of shownRigs) {
			const rig = track.rigs.get(index);
			const camera = rigAt(rig, tick);
			if (camera) drawCamera(context, camera, track.color, 0.4, 6, String(index));
		}
	}

	const states = [];
	for (const player of D.players) {
		const state = playerAt(player, tick);
		if (state) states.push(state);
	}
	states.sort((a, b) => (a.alive ? 1 : 0) - (b.alive ? 1 : 0));
	for (const state of states) drawPlayer(context, state);
	if (layers.facts) drawFacts(context);
	else document.getElementById('banner').innerHTML = '';

	tracks.forEach((track, index) => {
		const shot = onAirAt(track, tick);
		if (!shot) return;
		const ringColor = index === 0 ? '#ffe14d' : TRACK_COLORS[1];
		const radius = index === 0 ? 13 : 17;
		if (shot.target) drawRing(context, shot.target, ringColor, radius, false);
		if (shot.target2) drawRing(context, shot.target2, ringColor, radius, true);
		if (shot.kind === 'rig') {
			const rig = track.rigs.get(shot.rig);
			if (layers.trails) drawTrail(context, rig, track.color);
			const camera = rigAt(rig, tick);
			if (camera) drawCamera(context, camera, track.color, 1, 9, (comparing ? 'AB'[index] + ' ' : '') + rigName(shot.rig));
		} else if (shot.kind === 'fixed') {
			drawFixed(context, shot, track.color);
		}
	});
}

// ------------------------------------------------------------------ timeline

const TIMELINE_PAD = 10;
const ROW_FACTS = 12, ROW_TRACK = 16, ROW_DIFF = 6, ROW_LABELS = 14;
let timelineBase = null;

function timelineHeight() {
	return ROW_LABELS + ROW_FACTS + tracks.length * ROW_TRACK + (comparing ? ROW_DIFF : 0) + 8;
}

function timelineX(value, width) {
	const span = Math.max(1, D.lastTick - D.firstTick);
	return TIMELINE_PAD + (value - D.firstTick) / span * (width - 2 * TIMELINE_PAD);
}

function timelineTick(x, width) {
	const span = Math.max(1, D.lastTick - D.firstTick);
	return Math.round(D.firstTick + (x - TIMELINE_PAD) / (width - 2 * TIMELINE_PAD) * span);
}

// The ticks where the tracks differ in kind and target on air.
function disagreements() {
	const bounds = new Set();
	for (const track of tracks) for (const shot of track.shots) { bounds.add(shot.bt); bounds.add(shot.end); }
	const sorted = Array.from(bounds).sort((a, b) => a - b);
	const spans = [];
	for (let i = 0; i + 1 < sorted.length; i++) {
		const middle = sorted[i];
		if (airKey(onAirAt(tracks[0], middle)) !== airKey(onAirAt(tracks[1], middle))) spans.push([sorted[i], sorted[i + 1]]);
	}
	return spans;
}

function buildTimelineBase() {
	const ratio = window.devicePixelRatio || 1;
	const width = timelineCanvas.clientWidth, height = timelineHeight();
	const canvas = document.createElement('canvas');
	canvas.width = Math.round(width * ratio);
	canvas.height = Math.round(height * ratio);
	const context = canvas.getContext('2d');
	context.setTransform(ratio, 0, 0, ratio, 0, 0);
	context.fillStyle = '#8a909a';
	context.font = '10px system-ui, sans-serif';
	const minutes = (D.lastTick - D.firstTick) * INTERVAL / 60;
	const step = minutes > 40 ? 5 : minutes > 12 ? 2 : 1;
	for (let minute = 0; minute <= minutes; minute += step) {
		const x = timelineX(D.firstTick + minute * 60 / INTERVAL, width);
		context.fillRect(x, ROW_LABELS - 3, 1, 3);
		context.fillText(minute + 'm', x + 2, ROW_LABELS - 3);
	}
	let y = ROW_LABELS;
	for (const fact of facts) {
		const x = timelineX(fact.tick, width);
		const tall = fact.kind !== 'kill';
		context.fillStyle = FACT_COLORS[fact.kind];
		context.fillRect(x, y + (tall ? 0 : ROW_FACTS / 2), tall ? 2 : 1, tall ? ROW_FACTS - 1 : ROW_FACTS / 2 - 1);
	}
	y += ROW_FACTS;
	for (const track of tracks) {
		for (const shot of track.shots) {
			const x0 = timelineX(shot.bt, width), x1 = timelineX(shot.end, width);
			context.fillStyle = KIND_COLORS[shot.kind] || '#777777';
			context.fillRect(x0, y + 1, Math.max(1, x1 - x0), ROW_TRACK - 3);
			if (!shot.extend) {
				context.fillStyle = '#111111';
				context.fillRect(x0, y + 1, 1, ROW_TRACK - 3);
			}
		}
		y += ROW_TRACK;
	}
	if (comparing) {
		context.fillStyle = '#ff4d4d';
		for (const [from, to] of disagreements()) {
			const x0 = timelineX(from, width), x1 = timelineX(to, width);
			context.fillRect(x0, y + 1, Math.max(1, x1 - x0), ROW_DIFF - 1);
		}
	}
	timelineBase = canvas;
}

function drawTimeline() {
	const ratio = window.devicePixelRatio || 1;
	const width = timelineCanvas.clientWidth, height = timelineHeight();
	const context = timelineContext;
	context.setTransform(1, 0, 0, 1, 0, 0);
	context.clearRect(0, 0, timelineCanvas.width, timelineCanvas.height);
	if (timelineBase) context.drawImage(timelineBase, 0, 0);
	context.setTransform(ratio, 0, 0, ratio, 0, 0);
	const x = timelineX(tick, width);
	context.fillStyle = '#ffffff';
	context.fillRect(x - 0.5, 0, 1.5, height);
}

// ------------------------------------------------------------------ side panel
)PAGE"
R"PAGE(
function shotRows(shot, track) {
	const rows = [
		['kind', shot.kind + (shot.kind === 'rig' ? ' (' + rigName(shot.rig) + ')' : shot.kind === 'fixed' ? ' (camera ' + shot.camera + ')' : '')],
		['reason', shot.reason],
		['target', describeClient(shot.target, tick)],
		['score', shot.score.toFixed(1)],
		['duration', shot.duration.toFixed(2) + ' s' + (shot.extend ? ', extends' : '')],
		['started', formatTime(shot.bt) + ' (tick ' + shot.bt + ')'],
	];
	if (shot.target2) rows.splice(3, 0, ['target2', describeClient(shot.target2, tick)]);
	if (shot.event) rows.push(['event', formatTime(shot.event) + ' (tick ' + shot.event + ')']);
	if (shot.kind === 'rig') {
		const rig = track.rigs.get(shot.rig);
		const camera = rigAt(rig, tick);
		if (camera && !camera.usable) rows.push(['rig', 'not usable now']);
		for (const row of rigSegmentRows(rig)) rows.push(row);
	}
	return rows;
}

// The rig's segment through tick: its speed and turn rate against the
// limits, and the marks of the sample it starts at.
function rigSegmentRows(rig) {
	if (!rig) return [];
	const i = lastAtOrBefore(rig.t, tick);
	if (i < 0) return [];
	const rows = [];
	const next = i + 1;
	if (next < rig.t.length && rig.v[next] >= 0) {
		rows.push(['speed', rig.v[next] + ' u/s' + (rig.v[next] > D.limits.speed ? ' (over ' + D.limits.speed + ')' : '')]);
		rows.push(['turn', rig.w[next] + ' deg/s' + (rig.w[next] > D.limits.turn ? ' (over ' + D.limits.turn + ')' : '')]);
	}
	const marks = rig.m[i];
	const notes = [];
	if (marks & MARK_SOLID) notes.push('inside solid');
	if (marks & MARK_BLOCKED) notes.push('path blocked');
	if (marks & MARK_HIDDEN) notes.push('subject hidden');
	if (notes.length) rows.push(['traces', notes.join(', ')]);
	return rows;
}

let onAirHtml = '';
function updateOnAir() {
	const parts = [];
	const onAir = tracks.map(track => onAirAt(track, tick));
	tracks.forEach((track, index) => {
		const shot = onAir[index];
		let badge = '';
		if (comparing && index === 1) {
			const agree = airKey(onAir[0]) === airKey(onAir[1]);
			badge = '<span class="badge ' + (agree ? 'agree">same kind and target' : 'differ">differs') + '</span>';
		}
		parts.push('<div class="onAirTrack"><div class="name" style="color:' + track.color + '">' +
			(comparing ? 'AB'[index] + ': ' : '') + escapeHtml(track.name) + '</div>' + (badge ? '<div>' + badge + '</div>' : ''));
		if (!shot) {
			const last = shotAt(track, tick);
			parts.push('<div>nothing on air' + (last ? ' (last shot ended ' + formatTime(last.end) + ')' : '') + '</div></div>');
			return;
		}
		parts.push('<table>' + shotRows(shot, track).map(row => '<tr><td>' + row[0] + '</td><td>' + escapeHtml(row[1]) + '</td></tr>').join('') + '</table></div>');
	});
	const html = parts.join('');
	if (html !== onAirHtml) {
		document.getElementById('onAir').innerHTML = html;
		onAirHtml = html;
	}
}

function buildShotList() {
	const track = tracks[listTrack];
	const other = comparing ? tracks[1 - listTrack] : null;
	const rows = track.shots.map(shot => {
		const classes = [];
		if (shot.extend) classes.push('ext');
		if (other && !hasTwin(shot, other)) classes.push('diff');
		return '<tr data-tick="' + shot.bt + '" data-index="' + shot.index + '" class="' + classes.join(' ') + '">' +
			'<td>' + formatTime(shot.bt) + '</td><td style="color:' + (KIND_COLORS[shot.kind] || '#aaa') + '">' + escapeHtml(shot.kind) + '</td>' +
			'<td>' + escapeHtml(shot.reason) + '</td><td>' + (shot.target || '') + '</td>' +
			'<td>' + shot.duration.toFixed(2) + '</td><td>' + shot.score.toFixed(0) + '</td></tr>';
	});
	document.getElementById('shotList').innerHTML = '<table>' + rows.join('') + '</table>';
	currentRow = null;
	const tabs = document.getElementById('tabs');
	tabs.innerHTML = '';
	if (!comparing) return;
	tracks.forEach((t, index) => {
		const button = document.createElement('button');
		button.textContent = 'AB'[index];
		button.title = t.name + (index === listTrack ? '' : ' (red edge: no identical shot in the other)');
		if (index === listTrack) button.className = 'active';
		button.onclick = () => { listTrack = index; buildShotList(); dirty = true; };
		tabs.appendChild(button);
	});
}

function updateShotList() {
	const shot = shotAt(tracks[listTrack], tick);
	const row = shot ? document.querySelector('#shotList tr[data-index="' + shot.index + '"]') : null;
	if (row === currentRow) return;
	if (currentRow) currentRow.classList.remove('current');
	currentRow = row;
	if (!row) return;
	row.classList.add('current');
	row.scrollIntoView({block: 'nearest'});
}

function buildToggles() {
	const layerToggles = document.getElementById('layerToggles');
	const entries = [['backdrop', 'map'], ['density', 'where players walked'], ['trails', 'rig trail'], ['facts', 'facts'], ['labels', 'labels']];
	for (const [key, label] of entries) {
		if (key === 'backdrop' && !D.backdrop) continue;
		const element = document.createElement('label');
		const box = document.createElement('input');
		box.type = 'checkbox';
		box.checked = layers[key];
		box.onchange = () => { layers[key] = box.checked; dirty = true; };
		element.appendChild(box);
		element.appendChild(document.createTextNode(' ' + label));
		layerToggles.appendChild(element);
	}
	const rigIndices = new Set();
	for (const track of tracks) for (const index of track.rigs.keys()) rigIndices.add(index);
	const sorted = Array.from(rigIndices).sort((a, b) => a - b);
	const rigToggles = document.getElementById('rigToggles');
	const boxes = [];
	const all = document.createElement('button');
	all.textContent = 'all rigs';
	const none = document.createElement('button');
	none.textContent = 'none';
	rigToggles.appendChild(all);
	rigToggles.appendChild(none);
	for (const index of sorted) {
		const element = document.createElement('label');
		const box = document.createElement('input');
		box.type = 'checkbox';
		box.onchange = () => { if (box.checked) shownRigs.add(index); else shownRigs.delete(index); dirty = true; };
		boxes.push([box, index]);
		element.appendChild(box);
		element.appendChild(document.createTextNode(' ' + (index === RIG_WIDE || index === RIG_POINT ? rigName(index) + ' ' + index : index)));
		rigToggles.appendChild(element);
	}
	const setAll = shown => {
		for (const [box, index] of boxes) {
			box.checked = shown;
			if (shown) shownRigs.add(index); else shownRigs.delete(index);
		}
		dirty = true;
	};
	all.onclick = () => setAll(true);
	none.onclick = () => setAll(false);

	const legend = [];
	for (const kind in KIND_COLORS) legend.push('<span><i style="background:' + KIND_COLORS[kind] + '"></i>' + kind + '</span>');
	for (const kind in FACT_COLORS) legend.push('<span><i style="background:' + FACT_COLORS[kind] + '"></i>' + FACT_NAMES[kind] + '</span>');
	legend.push('<span><i style="background:' + OVER_SPEED_COLOR + '"></i>over ' + D.limits.speed + ' u/s</span>');
	legend.push('<span><i style="background:' + OVER_TURN_COLOR + '"></i>over ' + D.limits.turn + ' deg/s</span>');
	if (D.traced) {
		legend.push('<span><i style="background:' + SOLID_COLOR + '"></i>in solid or blocked</span>');
		legend.push('<span><i style="background:none;border:1.5px solid ' + HIDDEN_COLOR + ';border-radius:50%"></i>subject hidden</span>');
	}
	if (comparing) {
		legend.push('<span><i style="background:#ff4d4d"></i>A and B differ</span>');
		tracks.forEach((track, index) => legend.push('<span><i style="background:' + track.color + '"></i>camera ' + 'AB'[index] + '</span>'));
	}
	document.getElementById('legend').innerHTML = legend.join('');
}

// ------------------------------------------------------------------ input and loop

function resize() {
	const ratio = window.devicePixelRatio || 1;
	const wrap = document.getElementById('mapWrap');
	mapCanvas.width = Math.round(wrap.clientWidth * ratio);
	mapCanvas.height = Math.round(wrap.clientHeight * ratio);
	timelineCanvas.style.height = timelineHeight() + 'px';
	timelineCanvas.width = Math.round(timelineCanvas.clientWidth * ratio);
	timelineCanvas.height = Math.round(timelineHeight() * ratio);
	if (!viewMoved) fitView();
	buildTimelineBase();
	dirty = true;
}

function setPlaying(value) {
	playing = value;
	lastFrameTime = null;
	document.getElementById('play').textContent = playing ? 'Pause' : 'Play';
}

function setupInput() {
	document.getElementById('play').onclick = () => setPlaying(!playing);
	const speedSelect = document.getElementById('speed');
	for (const value of SPEEDS) {
		const option = document.createElement('option');
		option.value = value;
		option.textContent = value + 'x';
		if (value === 1) option.selected = true;
		speedSelect.appendChild(option);
	}
	speedSelect.onchange = () => { speed = Number(speedSelect.value); };

	let drag = null;
	mapCanvas.addEventListener('mousedown', event => {
		drag = {x: event.clientX, y: event.clientY};
		mapCanvas.classList.add('dragging');
	});
	window.addEventListener('mousemove', event => {
		if (!drag) return;
		view.cx -= (event.clientX - drag.x) / view.scale;
		view.cy += (event.clientY - drag.y) / view.scale;
		viewMoved = true;
		drag = {x: event.clientX, y: event.clientY};
		dirty = true;
	});
	window.addEventListener('mouseup', () => { drag = null; mapCanvas.classList.remove('dragging'); });
	mapCanvas.addEventListener('wheel', event => {
		event.preventDefault();
		const rect = mapCanvas.getBoundingClientRect();
		const sx = event.clientX - rect.left, sy = event.clientY - rect.top;
		const [wx, wy] = toWorld(sx, sy);
		view.scale *= Math.exp(-event.deltaY * 0.0015);
		view.scale = Math.max(0.005, Math.min(20, view.scale));
		const [nx, ny] = toWorld(sx, sy);
		view.cx += wx - nx;
		view.cy += wy - ny;
		viewMoved = true;
		dirty = true;
	}, {passive: false});
	mapCanvas.addEventListener('dblclick', () => { viewMoved = false; fitView(); dirty = true; });

	let seeking = false;
	const seek = event => {
		const rect = timelineCanvas.getBoundingClientRect();
		setTick(timelineTick(event.clientX - rect.left, rect.width));
	};
	timelineCanvas.addEventListener('mousedown', event => { seeking = true; seek(event); });
	window.addEventListener('mousemove', event => { if (seeking) seek(event); });
	window.addEventListener('mouseup', () => { seeking = false; });

	document.getElementById('shotList').addEventListener('click', event => {
		const row = event.target.closest('tr');
		if (row) setTick(Number(row.dataset.tick));
	});

	window.addEventListener('keydown', event => {
		if (event.target.tagName === 'SELECT' || event.target.tagName === 'INPUT') return;
		if (event.code === 'Space') { event.preventDefault(); setPlaying(!playing); }
		const step = Math.round((event.shiftKey ? 30 : 5) / INTERVAL);
		if (event.code === 'ArrowLeft') { event.preventDefault(); setTick(tick - step); }
		if (event.code === 'ArrowRight') { event.preventDefault(); setTick(tick + step); }
	});
	window.addEventListener('resize', resize);
}

function frame(time) {
	if (playing) {
		if (lastFrameTime !== null) {
			setTick(tick + (time - lastFrameTime) / 1000 * speed / INTERVAL);
			if (tick >= D.lastTick) setPlaying(false);
		}
		lastFrameTime = time;
	}
	if (dirty) {
		dirty = false;
		drawMap();
		drawTimeline();
		updateOnAir();
		updateShotList();
		document.getElementById('clock').textContent = formatTime(tick) + ' / ' + formatTime(D.lastTick) + '  tick ' + Math.round(tick);
	}
	requestAnimationFrame(frame);
}
)PAGE"
R"PAGE(
document.getElementById('title').textContent = (D.map || D.timeline) + (comparing ? ' - A: ' + tracks[0].name + ', B: ' + tracks[1].name : ' - ' + tracks[0].name);
document.getElementById('metrics').textContent = tracks.map((track, index) =>
	(comparing ? 'AB'[index] + ': ' : '') + track.name + '\n' + track.metrics).join('\n');
document.getElementById('rigMetrics').innerHTML = '<h3>Rigs</h3>' + (D.traced ? '' : '<div>untraced: give --map for solid and hidden</div>') +
	tracks.map((track, index) => '<div class="name" style="color:' + track.color + '">' +
		(comparing ? 'AB'[index] + ': ' : '') + escapeHtml(track.name) + '</div><table><tr><td></td><td>on air</td><td>all rigs</td></tr>' +
		track.rigRows.map(row => '<tr>' + row.map(cell => '<td>' + escapeHtml(cell) + '</td>').join('') + '</tr>').join('') +
		'</table>').join('');
buildToggles();
buildShotList();
setupInput();
resize();
requestAnimationFrame(frame);
</script>
</body>
</html>
)PAGE";

std::string EscapedHtml(const std::string &text) {
	std::string escaped;
	for (char character : text) {
		switch (character) {
			case '&': escaped += "&amp;"; break;
			case '<': escaped += "&lt;"; break;
			case '>': escaped += "&gt;"; break;
			case '"': escaped += "&quot;"; break;
			default: escaped += static_cast<unsigned char>(character) < 0x80 ? character : '?';
		}
	}
	return escaped;
}

}  // namespace

std::string ViewPage(const std::string &title, const std::string &dataJson) {
	return kPageHead + EscapedHtml(title) + kPageStyle + dataJson + kPageScript;
}

}  // namespace lab
