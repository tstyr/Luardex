// Minimal API 0 probe for the well-formed host messages in power-test.json.
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

// ReadLine would also deliver an unterminated message at EOF.
static IEnumerable<byte[]> Frames()
{
    using var input = new BufferedStream(Console.OpenStandardInput());
    var line = new List<byte>();
    while (input.ReadByte() is int b && b >= 0)
    {
        if (b != '\n')
        {
            if (line.Count <= 65537) line.Add((byte)b);
            continue;
        }
        if (line.Count > 0 && line[^1] == '\r') line.RemoveAt(line.Count - 1);
        if (line.Count is > 0 and <= 65536) yield return line.ToArray();
        line.Clear();
    }
}

Console.OutputEncoding = new UTF8Encoding(false);
var utf8 = new UTF8Encoding(false, true);
bool ready = false;
string label = "—";
foreach (var line in Frames())
{
    JsonObject? msg;
    try { msg = JsonNode.Parse(utf8.GetString(line)) as JsonObject; }
    catch (JsonException) { continue; }
    catch (DecoderFallbackException) { continue; }
    if (msg?["jsonrpc"]?.ToString() != "2.0" || msg["method"] is not JsonValue field
        || !field.TryGetValue<string>(out var method) || string.IsNullOrEmpty(method)
        || msg.ContainsKey("result") || msg.ContainsKey("error")
        || (msg.ContainsKey("params") && msg["params"] is not JsonObject)) continue;
    var p = msg["params"] as JsonObject;
    if (!msg.ContainsKey("id"))
    {
        if (method == "shutdown") break;
        if (ready && method == "event" && p?["name"]?.ToString() == "power.changed")
        {
            label = p["data"] is JsonObject data && data["percent"] is JsonValue value
                && value.TryGetValue<int>(out int n) && n is >= 0 and <= 100 ? $"{n}%" : "—";
            Console.WriteLine(JsonSerializer.Serialize(new { jsonrpc = "2.0", method = "invalidate" }));
        }
        continue;
    }
    if (msg["id"] is not JsonValue key || !key.TryGetValue<int>(out int id) || id <= 0) continue;
    object reply;
    switch (method)
    {
        case "initialize" when !ready && p != null && p["apiVersion"] is JsonValue version
            && version.TryGetValue<int>(out int api) && api == 0 && p["id"] is JsonValue name
            && name.TryGetValue<string>(out var pluginId) && !string.IsNullOrEmpty(pluginId):
            ready = true;
            reply = new { jsonrpc = "2.0", id, result = new { apiVersion = 0 } };
            break;
        case "render" when ready && p != null && p["target"]?.ToString() == "topbar":
            var items = new[] { new { type = "text", text = label } };
            reply = new { jsonrpc = "2.0", id, result = new { items } };
            break;
        default:
            var code = method is "render" or "initialize" ? -32602 : -32601;
            reply = new { jsonrpc = "2.0", id, error = new { code, message = "Request rejected" } };
            break;
    }
    Console.WriteLine(JsonSerializer.Serialize(reply));
}
