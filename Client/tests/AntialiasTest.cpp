#include <bgfx/bgfx.h>
#include <cmath>
#include <cstdio>
#include <vector>
#include "TRenderShaders.h"
#include "TSmaa.h"
#include "TVisualLod.h"

using namespace bgfx;

bool TestVisualLod()
{
    // Character.TMH at offset 20703605. Repeatedly straddle the first
    // threshold (7 at scale 1.4) before leaving the band in each direction.
    const std::vector<float> distances = {5,8,12,22};
    int raw = 0, shown = 0, flips = 0, changes = 0;
    for(float d : {6.9f,7.05f,6.96f,7.01f,6.99f,7.35f,7.02f,6.99f,6.7f}) {
        const int next = d > 7;
        const int level = TVisualLod::Select(distances,1.4f,d,next,shown);
        flips += next!=raw;
        changes += level!=shown;
        raw = next;
        shown = level;
    }
    printf("LOD raw=%d shown=%d\n",flips,changes);
    return flips==6 && changes==2 && !shown &&
        TVisualLod::Select(distances,1.4f,11.21f,2,0)==2 &&
        TVisualLod::Select(distances,1.4f,6.99f,0,4)==0 &&
        TVisualLod::Select(std::vector<float>{5,5},1.f,4.99f,0,1)==0 &&
        TVisualLod::Select(std::vector<float>{5,4},1.f,5.01f,1,0)==1 &&
        TVisualLod::Select(std::vector<float>{5,5.1f},1.f,5.03f,1,0)==1;
}

// A static, shallow silhouette and an isolated 1px line rendered at native
// resolution. Compare against geometric pixel coverage in linear light.
bool TestAntialiasing(unsigned width, unsigned height)
{
    const int w = int(width), h = int(height);
    const auto scene = createUniform("u_scene",UniformType::Vec4,21);
    const auto tex0 = createUniform("s_tex0",UniformType::Sampler);
    const auto tex1 = createUniform("s_tex1",UniformType::Sampler);
    const auto tex2 = createUniform("s_tex2",UniformType::Sampler);
    const UniformHandle samplers[] = {tex0,tex1,tex2};
    TSmaaTargets targets;
    if(!targets.Prepare(w,h)) return false;
    float data[84] = {};
    data[48] = 1.0f/w; data[49] = 1.0f/h; data[81] = 1;
    const auto program = [](const TFFPSHADER& fs) {
        return createProgram(createShader(makeRef(g_screen_vs_dx11,sizeof(g_screen_vs_dx11))),
            createShader(makeRef(fs.m_pDX11,fs.m_nDX11)),true);
    };
    const auto finish = program(g_finish_fs);
    const auto detect = program(g_smaa_edges_fs);
    const auto calculate = program(g_smaa_weights_fs);
    const auto blend = program(g_smaa_finish_fs);
    const float vertices[] = {-1,-1, 3,-1, -1,3};
    VertexLayout layout;
    layout.begin().add(Attrib::Position,2,AttribType::Float).end();
    const auto triangle = createVertexBuffer(copy(vertices,sizeof(vertices)),layout);
    std::vector<uint32_t> pixels(w*h);
    for (int y=0; y<h; ++y)
        for (int x=0; x<w; ++x)
            pixels[y*w+x] = (y==20 || (y-h/2)*8+3>=x-w/2) ? 0xff797979 : 0xff090909;
    const auto image = createTexture2D(w,h,false,1,TextureFormat::RGBA8,
        BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,copy(pixels.data(),w*h*4));
    const auto out = createFrameBuffer(w,h,TextureFormat::RGBA8);
    const auto readback = createTexture2D(w,h,false,1,TextureFormat::RGBA8,
        BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
    const auto draw = [&](ViewId view, FrameBufferHandle target, ProgramHandle shader) {
        setViewRect(view,0,0,w,h);
        setViewFrameBuffer(view,target);
        setViewClear(view,BGFX_CLEAR_COLOR,0);
        setVertexBuffer(0,triangle);
        setUniform(scene,data,21);
        setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        submit(view,shader);
    };
    bool pass = true;
    float errors[3] = {};
    for(int mode=0; mode<3; ++mode) {
        data[79] = float(mode);
        if(mode==2)
            targets.Filter(image,samplers,detect,calculate,[&](auto fb,auto shader,bool clear) {
                draw(clear ? 10 : 11,fb,shader);
            });
        setTexture(0,tex0,image);
        setTexture(1,tex1,image);
        draw(12,out,mode==2 ? blend : finish);
        TextureRegion src,dst;
        src.init(getTexture(out)); dst.init(readback);
        blit(13,dst,src);
        const auto ready = bgfx::read(dst,pixels.data());
        for(int i=0; frame()<ready; ++i) if(i>10) { pass=false; break; }
        double error = 0;
        int maxStep = 0;
        for(int x=w/2-256; x<w/2+256; ++x)
            for(int y=h/2-34; y<=h/2+34; ++y) {
                int hits = 0;
                for(int v=0; v<8; ++v)
                    for(int u=0; u<8; ++u)
                        hits += ((y-h/2)*8+v+0.5)*8 >= (x-w/2)*8+u+0.5;
                const double expected = std::sqrt(255.0*(9.0+112.0*hits/64.0));
                const int value = pixels[y*w+x]&255;
                const int step = std::abs(value-int(pixels[y*w+x-1]&255));
                if(step>maxStep) maxStep=step;
                error += (value-expected)*(value-expected);
            }
        errors[mode] = float(std::sqrt(error/512));
        const int line = pixels[20*w+w/2]&255;
        printf("AA %dx%d mode=%d edge_error=%.3f max_step=%d line=%d\n",w,h,mode,errors[mode],maxStep,line);
        pass &= line>=170 && (pixels[w+w/2]&255)==48 && (mode!=2 || maxStep<30);
    }
    pass &= errors[1]<errors[0] && errors[2]<errors[1];
    targets.Release();
    destroy(tex2); destroy(detect); destroy(calculate); destroy(blend);
    destroy(triangle); destroy(finish); destroy(scene); destroy(tex0); destroy(tex1);
    destroy(image); destroy(out); destroy(readback);
    return pass;
}
