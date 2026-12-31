using System;
using BunnyLoader;
using Terraria.Localization;

namespace Terraria.ModLoader.Config;

internal sealed class SodiumSettings : ModConfig
{
    sealed class Owner : Mod { }

    public override ConfigScope Mode => ConfigScope.ClientSide;

    public bool DisableDust = Environment.GetEnvironmentVariable("BL_ARM32_HIDE_DUST") == "1";
    public bool DisableGore = Environment.GetEnvironmentVariable("BL_ARM32_HIDE_GORE") == "1";
    public bool SimpleSky = Environment.GetEnvironmentVariable("BL_SIMPLE_SCENERY") == "1";
    public bool DisableRain;
    public bool DisableStars;
    public bool DisableLensFlare;
    public bool OverrideResolution;
    [Range(25, 100), Increment(5), Slider]
    public int ResolutionScale = 80;
    [Range(0, 100), Increment(5), Slider]
    public int Sharpness;
    [Range(-50, 50), Increment(5), Slider]
    public int Contrast;
    [Range(-100, 50), Increment(5), Slider]
    public int Saturation;
    [Range(-25, 25), Increment(5), Slider]
    public int Brightness;

    internal static void Install()
    {
        if (IntPtr.Size != 4 || Environment.GetEnvironmentVariable("BL_ARM32_SODIUM") != "1") return;
        try
        {
            var owner = new Owner { DisplayName = "ARM32 Sodium", Uid = "2ff5d2dd-4af1-4cf4-b33c-d38f4eedd216" };
            var settings = new SodiumSettings { Mod = owner, Name = "ARM32Sodium" };
            ConfigManager.Add(settings);
            ConfigManager.Changed(settings);
        }
        catch (Exception e) { Log.Error($"ARM32 Sodium config: {e}"); }
    }

    public override unsafe void OnChanged()
    {
        int flags = (DisableGore ? 1 : 0) | (DisableDust ? 2 : 0) | (SimpleSky ? 4 : 0)
            | (DisableRain ? 8 : 0) | (DisableStars ? 16 : 0) | (DisableLensFlare ? 32 : 0);
        Host.Native()->SodiumOptions(flags, OverrideResolution ? Math.Clamp(ResolutionScale, 25, 100) : 0);
        const string key = "ARM32Sodium.Image";
        if (Sharpness == 0 && Contrast == 0 && Saturation == 0 && Brightness == 0)
        {
            ScreenEffects.Kill(key);
            return;
        }
        ScreenEffects.Spawn<SodiumImage>(fx => {
            fx.Key = key;
            fx.Order = int.MaxValue;
            fx.Layer = ScreenEffects.Layer.Screen;
            fx.Fullscreen = true;
            fx.Intensity = Sharpness * .01f;
            fx.Uniforms["uAdjust"] = new Microsoft.Xna.Framework.Vector3(Contrast * .01f, Saturation * .01f, Brightness * .01f);
        });
    }

    internal static string? Caption(string name)
    {
        int index = name switch {
            nameof(DisableDust) => 0, nameof(DisableGore) => 1, nameof(SimpleSky) => 2,
            nameof(DisableRain) => 3, nameof(DisableStars) => 4, nameof(DisableLensFlare) => 5,
            nameof(OverrideResolution) => 6, nameof(ResolutionScale) => 7, nameof(Sharpness) => 8,
            nameof(Contrast) => 9, nameof(Saturation) => 10, nameof(Brightness) => 11, _ => -1
        };
        if (index < 0) return null;
        return (Language.ActiveCulture.Name switch {
            "pt-BR" => Pt, "es-ES" => Es, "ru-RU" => Ru, "zh-Hans" or "zh-CN" => Zh,
            "vi-VN" => Vi, "th-TH" => Th, _ => En
        })[index];
    }

    static readonly string[] En = "Disable dust|Disable gore|Simple sky|Hide rain|Hide stars|Hide lens flare|Override launcher scale|Resolution scale (%)|Sharpness|Contrast|Saturation|Brightness".Split('|');
    static readonly string[] Pt = "Desativar partículas|Desativar restos de inimigos|Céu simples|Ocultar chuva|Ocultar estrelas|Ocultar reflexo da lente|Substituir escala do launcher|Escala da resolução (%)|Nitidez|Contraste|Saturação|Brilho".Split('|');
    static readonly string[] Es = "Desactivar partículas|Desactivar restos|Cielo simple|Ocultar lluvia|Ocultar estrellas|Ocultar destellos|Sustituir escala del lanzador|Escala de resolución (%)|Nitidez|Contraste|Saturación|Brillo".Split('|');
    static readonly string[] Ru = "Отключить частицы|Скрыть останки|Простое небо|Скрыть дождь|Скрыть звёзды|Скрыть блики|Заменить масштаб лаунчера|Масштаб разрешения (%)|Резкость|Контраст|Насыщенность|Яркость".Split('|');
    static readonly string[] Zh = "禁用粒子|禁用残骸|简化天空|隐藏雨滴|隐藏星星|隐藏镜头光晕|覆盖启动器缩放|分辨率缩放 (%)|锐度|对比度|饱和度|亮度".Split('|');
    static readonly string[] Vi = "Tắt bụi|Tắt mảnh vỡ|Bầu trời đơn giản|Ẩn mưa|Ẩn sao|Ẩn lóa sáng|Ghi đè tỷ lệ trình chạy|Tỷ lệ độ phân giải (%)|Độ nét|Tương phản|Độ bão hòa|Độ sáng".Split('|');
    static readonly string[] Th = "ปิดฝุ่น|ปิดเศษซาก|ท้องฟ้าเรียบง่าย|ซ่อนฝน|ซ่อนดาว|ซ่อนแสงแฟลร์|แทนที่สเกลตัวเปิดเกม|สเกลความละเอียด (%)|ความคมชัด|ความเปรียบต่าง|ความอิ่มสี|ความสว่าง".Split('|');
}

internal sealed class SodiumImage : ModScreenEffect
{
    public override string Source => """
uniform vec3 uAdjust;
void main() {
    vec4 pixel = blScreen(vUV);
    vec3 rgb = pixel.rgb;
    if (uIntensity > 0.0) {
        vec2 stepUV = 1.0 / uResolution;
        vec3 a = blScreen(vUV + vec2(stepUV.x, 0.0)).rgb;
        vec3 b = blScreen(vUV - vec2(stepUV.x, 0.0)).rgb;
        vec3 c = blScreen(vUV + vec2(0.0, stepUV.y)).rgb;
        vec3 d = blScreen(vUV - vec2(0.0, stepUV.y)).rgb;
        vec3 lo = min(min(a,b), min(c,d));
        vec3 hi = max(max(a,b), max(c,d));
        vec3 detail = rgb - 0.25 * (a+b+c+d);
        rgb += clamp(detail * uIntensity, -0.25*(hi-lo), 0.25*(hi-lo));
    }
    float gray = dot(rgb, vec3(0.2126,0.7152,0.0722));
    rgb = mix(vec3(gray), rgb, 1.0 + uAdjust.y);
    rgb = (rgb - 0.5) * (1.0 + uAdjust.x) + 0.5 + uAdjust.z;
    fragColor = vec4(clamp(rgb, 0.0, 1.0), pixel.a);
}
""";
}
