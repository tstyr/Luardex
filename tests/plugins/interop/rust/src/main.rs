// Minimal API 0 probe for the well-formed host messages in power-test.json.
use serde_json::{json, Value};
use std::io::{self, BufRead, Write};

fn main() -> io::Result<()> {
    let mut ready = false;
    let mut label = String::from("—");
    let mut out = io::stdout().lock();
    let mut input = io::stdin().lock();
    let mut line = Vec::new();
    loop {
        line.clear();
        input.read_until(b'\n', &mut line)?;
        if line.pop() != Some(b'\n') {
            break;
        }
        if line.last() == Some(&b'\r') {
            line.pop();
        }
        if line.len() > 65536 {
            continue;
        }
        let Ok(msg) = serde_json::from_slice::<Value>(&line) else {
            continue;
        };
        let Some(method) = msg["method"].as_str() else {
            continue;
        };
        let p = &msg["params"];
        if msg["jsonrpc"] != "2.0"
            || method.is_empty()
            || msg.get("result").is_some()
            || msg.get("error").is_some()
            || msg.get("params").is_some_and(|v| !v.is_object())
        {
            continue;
        }
        if msg.get("id").is_none() {
            if method == "shutdown" {
                break;
            }
            if ready && method == "event" && p["name"] == "power.changed" {
                label = p["data"]["percent"]
                    .as_u64()
                    .filter(|n| *n <= 100)
                    .map_or_else(|| "—".to_string(), |n| format!("{n}%"));
                writeln!(out, "{}", json!({"jsonrpc":"2.0","method":"invalidate"}))?;
                out.flush()?;
            }
            continue;
        }
        let Some(id @ 1..=2147483647) = msg["id"].as_i64() else {
            continue;
        };
        let mut reply = json!({"jsonrpc":"2.0","id":id});
        match method {
            "initialize"
                if !ready
                    && p["apiVersion"] == 0
                    && p["id"].as_str().is_some_and(|s| !s.is_empty()) =>
            {
                ready = true;
                reply["result"] = json!({"apiVersion":0});
            }
            "render" if ready && p["target"] == "topbar" => {
                reply["result"] = json!({"items":[{"type":"text","text":label}]});
            }
            "render" | "initialize" => {
                reply["error"] = json!({"code":-32602,"message":"Invalid parameters"})
            }
            _ => reply["error"] = json!({"code":-32601,"message":"Unknown method"}),
        }
        writeln!(out, "{reply}")?;
        out.flush()?;
    }
    Ok(())
}
