// Runs HellForge's own readers over the mods: manifest, data spec, every model through to a finished unit, and the warbond.
using System.Text.Json;
using HellForge.Core;
using HellForge.Core.GameData;
using HellForge.LocalBackend;
using ProfileStore = HellForge.LocalBackend.ProfileStore;
foreach (var folder in args)
{
    var mod = ModCatalog.Parse(folder, EntityProfile.Current);
    if (!mod.NeedsLoader && mod.CodeDll == null) throw new Exception($"{mod.Id}: HellForge would not show it to other mods");
    using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder, "hellforge-data.json")));
    var units = 0; long bytes = 0;
    foreach (var r in doc.RootElement.GetProperty("patches").EnumerateArray().SelectMany(p => p.GetProperty("resources").EnumerateArray()))
    {
        if (!r.TryGetProperty("model", out var model)) continue;
        var nodes = Gltf.Read(File.ReadAllBytes(Path.Combine(folder, model.GetString()!)), _ => throw new Exception("an outside file"));
        var materials = r.GetProperty("materials").EnumerateObject().ToDictionary(p => p.Name, p => EngineHash.Murmur64A(System.Text.Encoding.UTF8.GetBytes(p.Value.GetString()!)));
        var (main, gpu) = UnitWriter.Write(ModelUnit.Build(nodes, materials, null));
        units++; bytes += main.Length + gpu.Length;
    }
    var (warbonds, problems) = ModWarbonds.Load([mod]);
    if (problems.Count > 0) throw new Exception(string.Join("; ", problems));
    Console.WriteLine($"{mod.Id}: ok, {units} units of {bytes / 1024} KB, {warbonds.Count} warbonds");
    foreach (var w in warbonds) foreach (var i in w.Pages.SelectMany(p => p.Items)) Console.WriteLine($"  item {i}");
}
// The ids the DLL must come to by itself, then each price bought from HellForge's own shop, as the picker's requests ask for them.
foreach (var k in new[] { "price-medals", "price-super-samples" }) Console.WriteLine($"{k} {ModWarbonds.ItemId("tg.flagship", "ship", k)}");
LocalBackend.CatalogueDirectory = Environment.GetEnvironmentVariable("CATALOGUE");
Shop.Check(args);

static class Shop
{
    public static void Check(string[] folders)
    {
        // two made-up ships whose prices bring no strike, next to the real ones
        const string Plain = """{"format":1,"warbonds":[{"key":"ship","name":"P","currency":"medals","pages":[{"items":[{"mixId":3608481516,"key":"price-medals","cost":50,"currency":"medals"},{"mixId":3608481516,"key":"price-forge-credits","cost":20,"currency":"forge-credits"}]}]}]}""";
        var problems = new List<string>();
        List<ModWarbonds.Warbond> all = [.. ModWarbonds.Load([.. folders.Select(f => ModCatalog.Parse(f, EntityProfile.Current))]).Item1];
        foreach (var mod in new[] { "test.one", "test.two" }) all.AddRange(ModWarbonds.Parse(mod, mod, JsonDocument.Parse(Plain).RootElement, problems));
        var fixtures = LocalBackend.LoadStartupFixtures();
        var file = Path.GetTempFileName();
        var strikes = all.SelectMany(w => w.Pages.SelectMany(p => p.Items)).Where(i => i.Sells.Kind == "stratagem").Select((i, n) =>
            $$"""{"mixId":{{4000000001 + (uint)n}},"stable":{{70001 + n}},"copyOf":1560416221,"mod":"{{i.Sells.Mod}}","name":"{{i.Sells.Name}}","kind":"stratagem"}""");
        File.WriteAllText(file, $$"""{"format":1,"items":[{{string.Join(",", strikes)}}]}""");
        JsonElement? Source(string path) => fixtures.TryGetValue(path, out var body) ? body : null;
        using var store = ProfileStore.Open(null, "starter");
        void Give(uint item, long amount) => store.TryChange((_, inventory) => { ProfileStore.AddItem(inventory, item, amount - ProfileStore.Held(inventory, item)); return true; });
        long Held(uint item) { long held = 0; store.TryChange((_, inventory) => { held = ProfileStore.Held(inventory, item); return false; }); return held; }
        var registered = new RegisteredItems(file) { Source = Source };
        var service = new ModWarbondService(all) { Source = Source, Registered = registered, Log = l => throw new Exception(l) };
        var catalogue = service.Apply("/Progression/items", fixtures["/Progression/items"]).EnumerateArray().GroupBy(i => i.GetProperty("mixId").GetUInt32()).ToDictionary(g => g.Key, g => g.First());
        var shop = new Purchases(store, id => catalogue.TryGetValue(id, out var item) ? item : null, service) { Registered = registered };
        if (service.Resolve().Sum(w => w.Sells.Count) != all.Sum(w => w.Pages.Sum(p => p.Items.Count))) throw new Exception("not all is on sale");
        var n = 0;
        foreach (var item in all.SelectMany(w => w.Pages.SelectMany(p => p.Items)))
        {
            using var ask = JsonDocument.Parse($$"""{"seasonPassItemId":{{item.Id}},"warId":801,"expectedCost":[{"mixId":{{item.CurrencyMixId}},"amount":{{item.Cost}}}]}""");
            Give(item.CurrencyMixId, item.Cost - 1);
            if (shop.Handle("/SeasonPass/item/buy", ask.RootElement).Status != 400) throw new Exception($"{item} was sold for too little");
            Give(item.CurrencyMixId, item.Cost);
            if (shop.Handle("/SeasonPass/item/buy", ask.RootElement).Status != 200 || Held(item.CurrencyMixId) != 0) throw new Exception($"{item} was not sold for its price");
            Give(item.CurrencyMixId, item.Cost);
            if (shop.Handle("/SeasonPass/item/buy", ask.RootElement).Status != 400 || Held(item.CurrencyMixId) != item.Cost) throw new Exception($"{item} was sold twice");
            n++;
        }
        File.Delete(file);
        Console.WriteLine($"shop: {n} parts of prices bought once each from HellForge's own shop, for the price and no less");
    }
}
