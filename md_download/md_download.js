// NetMD Wizard helper: download tracks from a Sony NetMD recorder to FLAC.
//
// Uses the ATRAC recovery exploits of netmd-exploits (the code behind
// Web MiniDisc Pro's homebrew download), then ffmpeg to encode FLAC.
//
// usage:  node md_download.js list
//         node md_download.js probe    <job.json>
//         node md_download.js download <job.json>
//
// job.json: {
//   "device": "1-5.1.4",            // libusb "bus-port.port" id, "" = first NetMD device
//   "ffmpeg": "C:/.../ffmpeg.exe",
//   "tmpDir": "C:/.../Temp",
//   "tracks": [ { "track": 0, "out": "C:/.../01 Title.flac",
//                 "meta": { "title": "...", "artist": "...", "album": "...", "track": "1/8" } } ]
// }
//
// Output: one JSON object per line on stdout:
//   {"ev":"status","msg":"..."}
//   {"ev":"progress","index":0,"read":12,"total":345}
//   {"ev":"done","index":0,"file":"..."}
//   {"ev":"error","msg":"..."}
//   {"ev":"finished","ok":3,"failed":0}
'use strict';

const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');
const usb = require('usb');
const { NetMD, NetMDInterface, DevicesIds } = require('netmd-js');
const { ExploitStateManager, AtracRecovery, getBestSuited, isCompatible } = require('netmd-exploits');

const emit = (o) => process.stdout.write(JSON.stringify(o) + '\n');
const status = (msg) => emit({ ev: 'status', msg });

// keep exploit / library chatter on stderr
const logger = {
    debug: (...a) => process.stderr.write('[debug] ' + a.map(String).join(' ') + '\n'),
    info: (...a) => process.stderr.write('[info] ' + a.map(String).join(' ') + '\n'),
    warn: (...a) => process.stderr.write('[warn] ' + a.map(String).join(' ') + '\n'),
    error: (...a) => process.stderr.write('[error] ' + a.map(String).join(' ') + '\n'),
    log: (...a) => process.stderr.write('[log] ' + a.map(String).join(' ') + '\n'),
    child() { return logger; },
};

function netmdDevices() {
    return usb.getDeviceList()
        .filter((d) => DevicesIds.some((x) => x.vendorId === d.deviceDescriptor.idVendor && x.deviceId === d.deviceDescriptor.idProduct))
        .map((d) => {
            const def = DevicesIds.find((x) => x.vendorId === d.deviceDescriptor.idVendor && x.deviceId === d.deviceDescriptor.idProduct);
            const ports = d.portNumbers && d.portNumbers.length ? d.portNumbers.join('.') : String(d.deviceAddress);
            return { dev: d, id: `${d.busNumber}-${ports}`, name: def ? def.name : 'NetMD' };
        });
}

async function openDevice(wanted) {
    const devs = netmdDevices();
    const found = wanted ? devs.find((d) => d.id === wanted) : devs[0];
    if (!found) {
        throw new Error(wanted ? `NetMD device ${wanted} not found` : 'No NetMD device found');
    }
    status(`Opening ${found.name} [USB ${found.id}]`);
    const webDev = await usb.WebUSBDevice.createInstance(found.dev);
    const netmd = new NetMD(webDev, 0);
    await netmd.init();
    return { netmd, iface: new NetMDInterface(netmd), name: found.name };
}

function runFfmpeg(ffmpeg, input, output, meta) {
    return new Promise((resolve, reject) => {
        const args = ['-hide_banner', '-loglevel', 'error', '-y', '-i', input, '-map_metadata', '-1'];
        for (const [k, v] of Object.entries(meta || {})) {
            if (v !== undefined && v !== null && String(v).length) {
                args.push('-metadata', `${k}=${v}`);
            }
        }
        args.push('-c:a', 'flac', '-sample_fmt', 's16', '-compression_level', '8', output);
        const p = spawn(ffmpeg, args, { windowsHide: true });
        let err = '';
        p.stderr.on('data', (d) => (err += d.toString()));
        p.on('error', reject);
        p.on('close', (code) => (code === 0 ? resolve() : reject(new Error(`ffmpeg failed (${code}): ${err.trim()}`))));
    });
}

async function withDevice(job, fn) {
    const { netmd, iface, name } = await openDevice(job.device || '');
    try {
        try { await iface.stop(); } catch (_) { /* not playing */ }
        status('Entering factory mode');
        const factory = await iface.factory();
        const esm = await ExploitStateManager.create(iface, factory, logger);
        status(`Firmware ${esm.device.versionCode || ''}`.trim());
        return await fn(esm, iface, name);
    } finally {
        try { await netmd.finalize(); } catch (_) { /* ignore */ }
    }
}

async function main() {
    const [cmd, jobFile] = process.argv.slice(2);

    if (cmd === 'list') {
        for (const d of netmdDevices()) emit({ ev: 'device', id: d.id, name: d.name });
        emit({ ev: 'finished' });
        return;
    }

    const job = JSON.parse(fs.readFileSync(jobFile, 'utf8'));

    if (cmd === 'probe') {
        await withDevice(job, async (esm) => {
            const ok = isCompatible(AtracRecovery, esm.device);
            emit({ ev: 'probe', compatible: !!ok, version: esm.device.versionCode || '' });
        });
        emit({ ev: 'finished' });
        return;
    }

    if (cmd !== 'download') throw new Error(`unknown command ${cmd}`);

    let ok = 0, failed = 0;
    await withDevice(job, async (esm) => {
        if (!isCompatible(AtracRecovery, esm.device)) {
            throw new Error('This recorder (firmware ' + (esm.device.versionCode || '?') + ') is not supported for track download');
        }
        const downloader = await esm.require(getBestSuited(AtracRecovery, esm.device));
        status(`Download method: ${downloader.constructor._name || downloader.constructor.name}`);
        try {
            for (let i = 0; i < job.tracks.length; i++) {
                const t = job.tracks[i];
                status(`Reading track ${t.track + 1}`);
                try {
                    const { data, extension } = await downloader.downloadTrack(t.track, (p) => {
                        emit({ ev: 'progress', index: i, read: p.read, total: p.total, action: p.action });
                    });
                    const tmp = path.join(job.tmpDir, `md_download_${process.pid}_${t.track}.${extension}`);
                    fs.writeFileSync(tmp, data);
                    status(`Encoding FLAC: ${path.basename(t.out)}`);
                    fs.mkdirSync(path.dirname(t.out), { recursive: true });
                    try {
                        await runFfmpeg(job.ffmpeg, tmp, t.out, t.meta);
                    } finally {
                        try { fs.unlinkSync(tmp); } catch (_) { /* ignore */ }
                    }
                    emit({ ev: 'done', index: i, file: t.out });
                    ok++;
                } catch (e) {
                    failed++;
                    emit({ ev: 'error', index: i, msg: String(e && e.message ? e.message : e) });
                }
            }
        } finally {
            status('Leaving download mode');
            await esm.unload(downloader);
        }
    });
    emit({ ev: 'finished', ok, failed });
}

main().then(
    () => process.exit(0),
    (e) => {
        emit({ ev: 'error', msg: String(e && e.message ? e.message : e) });
        emit({ ev: 'finished', ok: 0, failed: -1 });
        process.exit(1);
    }
);
