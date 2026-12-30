// VideoDot.h: colors are latched at the original PPU dot.
ByteAddressBuffer dots : register(t0, space0);
RWTexture2D<float4> image : register(u0, space1);
cbuffer Display : register(b0, space2)
{
    uint4 palettes[640]; // 5 presets x 8 emphasis combinations x 64 colors
    float scanlineFactor;
};

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint dotData = dots.Load((id.y * 256 + id.x) * 4);
    uint color = dotData;
    // Already resolved ARGB pixels can come from a saved or partial frame.
    if (dotData < (40u << 16))
    {
        bool blocked = (dotData & 0x4040u) == 0x4040u;
        uint sampleIndex = (dotData & 0x80u) && !blocked ? dotData >> 8 : dotData;
        uint index = (dotData >> 16) * 64 + (sampleIndex & 63u);
        color = palettes[index >> 2][index & 3u];
    }
    uint3 rgb = uint3(color >> 16, color >> 8, color) & 255u;
    if (id.y & 1u)
        rgb = uint3(float3(rgb) * scanlineFactor);
    image[id.xy] = float4(rgb, color >> 24) / 255.0;
}
