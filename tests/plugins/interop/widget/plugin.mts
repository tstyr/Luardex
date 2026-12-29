// Node 24. The developer chooses a trusted executable and fixed argv at startup.
// No RPC value, query or imported widget configuration can change the command.
import { execFile, type ChildProcess } from "node:child_process";
import { isAbsolute } from "node:path";

const [format, executable, ...args] = process.argv.slice(2);
if (!["string", "json", "glazewm"].includes(format) || !executable || !isAbsolute(executable)) {
    throw new Error("Expected string|json|glazewm, absolute executable path and optional arguments");
}

function project(stdout: Buffer): string {
    const raw = new TextDecoder("utf-8", { fatal: true }).decode(stdout).trim();
    let text: unknown = raw;
    if (format === "json") text = JSON.parse(raw)?.text;
    if (format === "glazewm") {
        const msg = JSON.parse(raw);
        if (msg?.success !== true || !Array.isArray(msg.data?.workspaces)) throw new Error("Query failed");
        const focused = msg.data.workspaces.filter((w: any) => w?.hasFocus === true);
        if (focused.length !== 1) throw new Error("No unique focus");
        text = focused[0].displayName || focused[0].name;
    }
    if (typeof text !== "string" || !text.length || text.length > 128 ||
        !text.isWellFormed() || /[\x00-\x1f\x7f]/.test(text)) throw new Error("Invalid text");
    return text;
}

function send(fields: object) {
    process.stdout.write(JSON.stringify({ jsonrpc: "2.0", ...fields }) + "\n");
}

let ready = false;
let shown = false;
let label = "…";
let pending: ChildProcess | undefined;

function refresh() {
    if (pending || !shown) return;
    const child = execFile(executable, args, {
        encoding: "buffer", shell: false, windowsHide: true, timeout: 5000, maxBuffer: 1024 * 1024
    }, (err, stdout) => {
        if (child !== pending) return; // Hidden or superseded.
        pending = undefined;
        try {
            label = err ? "取得失敗" : project(stdout);
        } catch {
            label = "形式エラー";
        }
        send({ method: "invalidate", params: {} });
    });
    pending = child;
    child.stdin?.end();
}

function hide() {
    shown = false;
    pending?.kill();
    pending = undefined;
}

function handle(line: Buffer): boolean {
    let msg;
    try {
        msg = JSON.parse(new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }).decode(line));
    } catch { return true; }
    if (msg?.jsonrpc !== "2.0" || typeof msg.method !== "string" || !msg.method ||
        "result" in msg || "error" in msg) return true;
    const { id, method, params: p = {} } = msg;
    if (!p || typeof p !== "object" || Array.isArray(p)) return true;
    if (id === undefined) {
        if (method === "shutdown") return false;
        if (ready && p.widget === "status") {
            if (method === "widget.shown") { shown = true; refresh(); }
            if (method === "widget.hidden") hide();
            if (method === "action" && p.id === "refresh") refresh();
        }
    } else if (Number.isInteger(id) && id >= 1 && id <= 2147483647) {
        if (method === "initialize" && !ready && p.apiVersion === 0 && typeof p.id === "string" && p.id) {
            ready = true;
            send({ id, result: { apiVersion: 0 } });
        } else if (method === "render" && ready && p.target === "widget" && p.widget === "status") {
            const children = [{ type: "text", text: label }, { type: "button", id: "refresh", label: "更新" }];
            send({ id, result: { view: { type: "column", children } } });
        } else {
            const code = ["render", "initialize"].includes(method) ? -32602 : -32601;
            send({ id, error: { code, message: "Request rejected" } });
        }
    }
    return true;
}

let buffer = Buffer.alloc(0);
input: for await (const chunk of process.stdin) {
    buffer = Buffer.concat([buffer, chunk]);
    let end;
    while ((end = buffer.indexOf(10)) !== -1) {
        const length = buffer[end - 1] === 13 ? end - 1 : end;
        if (length && length <= 65536 && !handle(buffer.subarray(0, length))) break input;
        buffer = buffer.subarray(end + 1);
    }
    if (buffer.length > 65537) break;
}
hide();
