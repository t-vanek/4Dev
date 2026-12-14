// Offscreen D3D12 regression for the embedded scene shaders (no account or game data).
#include <bgfx/bgfx.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "TRenderShaders.h"
#include "TShadowVolume.h"

using namespace bgfx;
bool TestAntialiasing(unsigned width, unsigned height);
bool TestVisualLod();

int main(int argc, char** argv)
{
    const bool hardware = argc == 2 && !strcmp(argv[1],"--gpu");
    if (argc > 1 && !hardware) return 2;
    Init init;
    init.type = RendererType::Direct3D12;
    init.swapChain.width = init.swapChain.height = 0;
    if (!hardware) init.vendorId = BGFX_PCI_ID_SOFTWARE_RASTERIZER;
    if (!bgfx::init(init)) return 2;
    if (getRendererType() != RendererType::Direct3D12) { shutdown(); return 3; }
    printf("D3D12 vendor=%04x device=%04x\n", getCaps()->vendorId, getCaps()->deviceId);
    constexpr int size = 64;
    const auto vs = createShader(makeRef(g_screen_vs_dx11, sizeof(g_screen_vs_dx11)));
    const auto shade = createProgram(vs, createShader(makeRef(g_shade_fs_dx11, sizeof(g_shade_fs_dx11))), true);
    const auto copyProgram = createProgram(createShader(makeRef(g_screen_vs_dx11, sizeof(g_screen_vs_dx11))),
        createShader(makeRef(g_copy_fs_dx11, sizeof(g_copy_fs_dx11))), true);
    const auto scene = createUniform("u_scene", UniformType::Vec4, 21);
    const auto land = createUniform("u_landscape", UniformType::Vec4, 3);
    const auto shadowOptions = createUniform("u_shadowOptions",UniformType::Vec4);
    float options[4] = {};
    UniformHandle tex[4];
    for (int i=0; i<4; i++) {
        char name[] = "s_tex0";
        name[5] += i;
        tex[i] = createUniform(name, UniformType::Sampler);
    }
    const float vertices[] = {-1,-1, 3,-1, -1,3};
    VertexLayout layout;
    layout.begin().add(Attrib::Position, 2, AttribType::Float).end();
    const auto triangle = createVertexBuffer(copy(vertices,sizeof(vertices)),layout);
    const auto frameBuffer = createFrameBuffer(size,size,TextureFormat::RGBA16F);
    const auto lit = createFrameBuffer(size,size,TextureFormat::RGBA8);
    const auto readback = createTexture2D(size,size,false,1,TextureFormat::RGBA8,
        BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
    const uint32_t grey = 0xff404040;
    const auto base = createTexture2D(1,1,false,1,TextureFormat::RGBA8,0,copy(&grey,4));
    TextureHandle nearMap = base, depthMap = base;
    // Plane at z=-1 facing a perpendicular sun. The central pixel is a highlight.
    float data[84] = {}, landscape[12] = {};
    data[0] = data[5] = data[15] = 1;
    data[11] = -1;
    data[48] = data[49] = 1.0f/size;
    data[58] = 1;
    int lastAlpha = -1;
    const auto readRed = [&]() {
        TextureRegion src,dst;
        src.init(getTexture(lit));
        dst.init(readback);
        blit(2,dst,src);
        uint8_t pixels[size*size*4] = {};
        const auto ready = bgfx::read(dst,pixels);
        for (int i=0; frame()<ready; ++i)
            if (i > 8) return -1;
        const auto* p = pixels + 4*(size/2*size+size/2);
        lastAlpha = p[3];
        return int(p[0]);
    };
    const auto test = [&](uint64_t alpha, float scale, bool water) {
        data[51] = water ? 2 : 1;
        data[83] = scale;
        setViewRect(0,0,0,size,size);
        setViewFrameBuffer(0,frameBuffer);
        setViewClear(0,BGFX_CLEAR_COLOR,0x000000ff);
        setTexture(0,tex[0],base);
        setUniform(scene,data,21);
        setVertexBuffer(0,triangle);
        setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
            BGFX_STATE_BLEND_FUNC_SEPARATE(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA,
                alpha, BGFX_STATE_BLEND_INV_SRC_ALPHA),191);
        submit(0,copyProgram);
        setViewRect(1,0,0,size,size);
        setViewFrameBuffer(1,lit);
        setTexture(0,tex[0],getTexture(frameBuffer));
        setTexture(1,tex[1],depthMap);
        setTexture(2,tex[2],nearMap);
        setTexture(3,tex[3],base);
        setUniform(shadowOptions,options);
        setUniform(scene,data,21);
        setUniform(land,landscape,3);
        setVertexBuffer(0,triangle);
        setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        submit(1,shade);
        const int r = readRed();
        printf("alpha=%llu scale=%.2f water=%d red=%d\n", (unsigned long long)alpha,scale,water,r);
        return r;
    };
    bool pass = true;
    // Populate every rotating descriptor heap with a known live texture.
    // Neither a hole in a later table nor a fully unbound draw may sample it.
    // Keep the texture alive so a regression reports the old red pixel safely.
    const auto copyDraw = [&](int slot) {
        setViewRect(0,0,0,size,size);
        setViewFrameBuffer(0,lit);
        if(slot >= 0) setTexture(uint8_t(slot),tex[slot],base);
        setUniform(scene,data,21);
        setVertexBuffer(0,triangle);
        setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        submit(0,copyProgram);
    };
    for(int i=0; i<8; ++i) { copyDraw(0); frame(); }
    copyDraw(1);
    const int hole = readRed();
    copyDraw(0);
    copyDraw(-1);
    const int empty = readRed();
    printf("Unbound DX12 texture red: sparse=%d empty=%d\n",hole,empty);
    pass &= hole == 0 && empty == 0;
    for (bool water : {false,true}) {
        const int baseline = test(BGFX_STATE_BLEND_ONE,1,water);
        const int ground = test(BGFX_STATE_BLEND_FACTOR,0.25f,water);
        const int prop = test(BGFX_STATE_BLEND_ONE,0.25f,water);
        const int actor = test(BGFX_STATE_BLEND_ZERO,1,water);
        const int character = test(BGFX_STATE_BLEND_ZERO,0.25f,water);
        const int matte = test(BGFX_STATE_BLEND_ONE,-1,water);
        const int mask = test(BGFX_STATE_BLEND_FACTOR,-2,water);
        pass &= baseline == prop && prop > ground && ground > matte && matte > 0 && mask == 0;
        pass &= actor == character && actor > 0;
    }
    // A tree behind the camera projects into view when the sun is behind
    // it. Turning the light away or moving it sideways must reject it.
    TShadowVolume volume;
    const float camera[] = {3000,70,5000}, sun[] = {0,0.6f,-0.8f};
    const float vp[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,1,0};
    volume.Set(camera,sun,vp);
    pass &= volume.Reaches(3000,76,4996,1);
    pass &= !volume.Reaches(3030,76,4996,1) && !volume.Reaches(3000,60,4996,1);
    pass &= !volume.Reaches(3000,190,4840,1);
    const float reverse[] = {0,0.6f,0.8f};
    volume.Set(camera,reverse,vp);
    pass &= !volume.Reaches(3000,76,4996,1);
    // A shadowed near split and a lit far split. Verify a continuous
    // blend through 16..20, with no second highlight on actor pixels.
    data[50] = 1.0f/size;
    data[76] = 1;
    data[82] = 76;
    data[27] = 0.5f;
    data[43] = 0.1f;
    int transition[5];
    for (int i=0; i<5; ++i) {
        data[11] = -float(16+i);
        transition[i] = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
        if (i) pass &= transition[i]>=transition[i-1];
        const int actor = test(BGFX_STATE_BLEND_ZERO,1,false);
        pass &= actor>0 && actor==test(BGFX_STATE_BLEND_ZERO,-1,false);
    }
    pass &= transition[0]<transition[2] && transition[2]<transition[4];
    printf("Split 16..20: %d %d %d %d %d\n",transition[0],transition[1],transition[2],transition[3],transition[4]);
    // A centred vertical depth edge. The former half-pixel offset shifts
    // the PCF kernel toward its lit half.
    uint32_t edge[size*size];
    for(int i=0; i<size*size; ++i) edge[i] = i%size<size/2 ? 0xff000000 : 0xffffffff;
    nearMap = createTexture2D(size,size,false,1,TextureFormat::RGBA8,
        BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT,copy(edge,sizeof(edge)));
    data[11] = -5;
    const int aligned = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
    options[0] = 1;
    const int shifted = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
    printf("Shadow edge: aligned=%d legacy=%d\n",aligned,shifted);
    pass &= aligned>transition[0] && shifted>aligned && shifted<transition[4];
    options[0] = 0;
    options[2] = 1;
    const int centre = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
    data[19] = 1.0f/size;
    const int half = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
    data[19] = 2.0f/size;
    const int one = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
    printf("Near PCF: centre=%d half=%d one=%d\n",centre,half,one);
    pass &= centre==aligned && shifted<half && half<one && one<=transition[4];
    data[19] = options[2] = 0;
    destroy(nearMap);
    nearMap = base;
    data[76] = 0;
    // A flat patch surrounded by closer depth samples. The diagnostic
    // switch must affect character AO alone, preserving the ground.
    for (int y=0; y<size; ++y)
        for (int x=0; x<size; ++x)
            edge[y*size+x] = std::abs(x-size/2)<=1 && std::abs(y-size/2)<=1 ? 0xff000000 : 0xff303030;
    depthMap = createTexture2D(size,size,false,1,TextureFormat::RGBA8,
        BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT,copy(edge,sizeof(edge)));
    data[10] = 1;
    data[11] = -1;
    data[59] = 10;
    data[77] = 10;
    options[0] = 0;
    const int occluded = test(BGFX_STATE_BLEND_ZERO,1,false);
    const int soil = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
    options[2] = 1;
    const int refined = test(BGFX_STATE_BLEND_ZERO,1,false);
    options[1] = 1;
    const int unoccluded = test(BGFX_STATE_BLEND_ZERO,1,false);
    const int sameSoil = test(BGFX_STATE_BLEND_FACTOR,0.25f,false);
    printf("Actor AO: on=%d off=%d ground=%d/%d\n",occluded,unoccluded,soil,sameSoil);
    pass &= occluded>0 && unoccluded>occluded && soil==sameSoil && soil>0;
    printf("Refined actor AO: %d\n",refined);
    pass &= refined>occluded && refined<unoccluded;
    destroy(depthMap);
    destroy(shadowOptions);
    data[10] = data[59] = data[77] = 0;
    // Pretransformed triangle with a constant world position. Look just
    // above the horizon beyond the range of screen-space reflections.
    const auto waterProgram = createProgram(createShader(makeRef(g_ffp_vs_1_dx11, sizeof(g_ffp_vs_1_dx11))),
        createShader(makeRef(g_water_fs_dx11, sizeof(g_water_fs_dx11))), true);
    const auto vsData = createUniform("u_tVS",UniformType::Vec4,9);
    const auto snapshot = createUniform("s_waterScene",UniformType::Sampler);
    const float screen[] = {-1,-1,0,1, 128,-1,0,1, -1,128,0,1};
    VertexLayout screenLayout;
    screenLayout.begin().add(Attrib::Position,4,AttribType::Float).end();
    const auto plane = createVertexBuffer(copy(screen,sizeof(screen)),screenLayout);
    float params[36] = {};
    params[18] = params[19] = size;
    data[54] = -100;
    data[57] = 1;
    data[58] = 0;
    data[75] = 1;
    landscape[5] = 1;
    landscape[9] = 0.3f;
    const auto horizon = [&](bool active, bool exterior, float height) {
        data[53] = height;
        landscape[3] = active ? 0 : -1;
        landscape[7] = exterior ? 1 : 0;
        setViewRect(1,0,0,size,size);
        setViewFrameBuffer(1,lit);
        setTexture(4,snapshot,base);
        setUniform(scene,data,21);
        setUniform(land,landscape,3);
        setUniform(vsData,params,9);
        setVertexBuffer(0,plane);
        setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        submit(1,waterProgram);
        return readRed();
    };
    const int sky = horizon(false,true,1);
    const int fog = horizon(true,true,1);
    const int interior = horizon(true,false,1);
    const int submerged = horizon(false,true,-1);
    const int underwater = horizon(true,true,-1);
    printf("Horizon red: baseline=%d exterior=%d interior=%d underwater=%d/%d\n",sky,fog,interior,submerged,underwater);
    pass &= sky > fog && fog > 0 && interior == sky && underwater == submerged && submerged > 0;
    destroy(waterProgram); destroy(snapshot); destroy(plane);
    // Test the production vertex path on an inclined, diffuse surface.
    // A view-space translation exercises the distance fade without
    // changing the screen footprint or the angle of reflection.
    const auto actorProgram = createProgram(createShader(makeRef(g_ffp_vs_4_dx11,sizeof(g_ffp_vs_4_dx11))),
        createShader(makeRef(g_ffp_fs_fast_dx11,sizeof(g_ffp_fs_fast_dx11))),true);
    const auto skinProgram = createProgram(createShader(makeRef(g_ffp_vs_6_dx11,sizeof(g_ffp_vs_6_dx11))),
        createShader(makeRef(g_ffp_fs_fast_dx11,sizeof(g_ffp_fs_fast_dx11))),true);
    const auto world = createUniform("u_tWorld",UniformType::Vec4,768);
    const auto view = createUniform("u_tView",UniformType::Vec4,4);
    const auto proj = createUniform("u_tViewProj",UniformType::Vec4,4);
    const auto material = createUniform("u_tMaterial",UniformType::Vec4,4);
    const auto lights = createUniform("u_tLights",UniformType::Vec4,56);
    const auto fast = createUniform("u_tFast",UniformType::Vec4,4);
    const auto ps = createUniform("u_tPS",UniformType::Vec4,9);
    const auto wind = createUniform("u_wind",UniformType::Vec4);
    const auto uv = createUniform("u_tTexXform",UniformType::Vec4,16);
    VertexLayout meshLayout;
    meshLayout.begin().add(Attrib::Position,3,AttribType::Float).add(Attrib::Normal,3,AttribType::Float).end();
    const float mesh[] = {-1,-1,0,0,0.6f,-0.8f, 3,-1,0,0,0.6f,-0.8f, -1,3,0,0,0.6f,-0.8f};
    const auto surface = createVertexBuffer(copy(mesh,sizeof(mesh)),meshLayout);
    // Weight one on bone 1. Rotating that bone turns the inclined surface
    // away from the sky while leaving the centre pixel covered.
    struct Skinned { float position[3], weights[3]; uint8_t indices[4]; float normal[3]; };
    Skinned rig[3] = {};
    for (int i=0; i<3; ++i) {
        memcpy(rig[i].position,mesh+6*i,3*sizeof(float));
        memcpy(rig[i].normal,mesh+6*i+3,3*sizeof(float));
        rig[i].weights[0] = 1;
        rig[i].indices[0] = 1;
    }
    VertexLayout skinLayout;
    skinLayout.begin().add(Attrib::Position,3,AttribType::Float).add(Attrib::Weight,3,AttribType::Float)
        .add(Attrib::Indices,4,AttribType::Uint8,true).add(Attrib::Normal,3,AttribType::Float).end();
    const auto skin = createVertexBuffer(copy(rig,sizeof(rig)),skinLayout);
    const float identity[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const float mat[16] = {1,1,1,0.4f, 1,1,1,1};
    const float selectDiffuse[] = {1,0,0,0, 0,0,0,1, 1,0,0,0, 0,0,0,1};
    const float zeros[224] = {};
    params[2] = 1;
    params[12] = params[13] = params[14] = 0.35f;
    params[34] = -8;
    const auto actorRed = [&](float mode,float distance,bool shadow = false,int bone = 0) {
        float palette[24];
        memcpy(palette,identity,12*sizeof(float));
        memcpy(palette+12,identity,12*sizeof(float));
        if(bone<0) palette[12] = palette[17] = -1;
        params[0] = bone ? 2 : 0;
        params[1] = 3;
        params[10] = 2;
        float eye[16], projection[16];
        memcpy(eye,identity,sizeof(eye));
        memcpy(projection,identity,sizeof(projection));
        eye[11] = distance;
        projection[10] = 0.01f;
        params[31] = shadow ? 1.0f : 0.0f;
        params[35] = mode;
        setViewRect(1,0,0,size,size);
        setViewFrameBuffer(1,lit);
        setViewClear(1,BGFX_CLEAR_COLOR,0);
        setVertexBuffer(0,bone ? skin : surface);
        setTexture(0,tex[0],base);
        setUniform(vsData,params,9);
        setUniform(world,palette,bone ? 6 : 3);
        setUniform(view,eye,4);
        setUniform(proj,projection,4);
        setUniform(material,mat,4);
        setUniform(lights,zeros,56);
        setUniform(fast,selectDiffuse,4);
        setUniform(ps,zeros,9);
        setUniform(wind,zeros);
        setUniform(uv,zeros,16);
        setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        submit(1,bone ? skinProgram : actorProgram);
        const int red = readRed();
        pass &= lastAlpha==102;
        return red;
    };
    const int original = actorRed(0,8), body = actorRed(1,8), gear = actorRed(2,8);
    const int fading = actorRed(2,22), farGear = actorRed(2,35), caster = actorRed(2,8,true);
    printf("Actor light: base=%d body=%d gear=%d fading=%d far=%d caster=%d alpha=%d\n",
        original,body,gear,fading,farGear,caster,lastAlpha);
    pass &= original==89 && body>original && gear>body && gear>fading && fading>original;
    pass &= farGear==original && caster==original;
    const int up = actorRed(1,8,false,1), down = actorRed(1,8,false,-1);
    printf("Skinned actor light: upward=%d downward=%d\n",up,down);
    pass &= up==body && down<up && down>original;
    destroy(skin); destroy(skinProgram);
    destroy(surface); destroy(actorProgram);
    for (auto u : {vsData,world,view,proj,material,lights,fast,ps,wind,uv}) destroy(u);
    for (auto s : tex) destroy(s);
    destroy(scene); destroy(land); destroy(triangle); destroy(base);
    destroy(shade); destroy(copyProgram); destroy(frameBuffer); destroy(lit); destroy(readback);
    pass &= TestVisualLod();
    pass &= TestAntialiasing(1920,1080);
    pass &= TestAntialiasing(3440,1440);
    shutdown();
    return pass ? 0 : 1;
}
