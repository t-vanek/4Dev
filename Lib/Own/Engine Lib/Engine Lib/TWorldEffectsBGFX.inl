// Part of CTRenderDeviceBGFX. Views are allocated in execution order:
// light depth x2, scene, optional water snapshot, lighting, bloom, resolve, UI.
		static constexpr DWORD PROGRAM_SHADOW = 0x200, PROGRAM_WATER = 0x400, PROGRAM_LANDSCAPE = 0x800;
		static constexpr uint16_t SHADOW_SIZE[] = {0, 768, 1024, 1536};
		static constexpr uint32_t FX_LINEAR = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
		static constexpr uint32_t FX_POINT = FX_LINEAR | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT;
		struct Effects
		{
			bool active = false, prelit = false;
			uint16_t w = 0, h = 0, shadowSize = 0;
			bgfx::ViewId shadowView[2] = {};
			bgfx::FrameBufferHandle scene = BGFX_INVALID_HANDLE;
			bgfx::FrameBufferHandle snapshot = BGFX_INVALID_HANDLE;
			bgfx::FrameBufferHandle lit = BGFX_INVALID_HANDLE;
			bgfx::FrameBufferHandle bloom = BGFX_INVALID_HANDLE;
			struct ShadowPair
			{
				bgfx::FrameBufferHandle maps[2] = { BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE };
			};
			ShadowPair shadows[sizeof(SHADOW_SIZE)/sizeof(*SHADOW_SIZE)];
			unsigned shadowLevel = 0;
			bgfx::ShaderHandle shadowShader = BGFX_INVALID_HANDLE;
			bgfx::ShaderHandle waterShader = BGFX_INVALID_HANDLE;
			bgfx::ProgramHandle shade = BGFX_INVALID_HANDLE;
			bgfx::ProgramHandle extract = BGFX_INVALID_HANDLE;
			bgfx::ProgramHandle finish = BGFX_INVALID_HANDLE;
			bgfx::ProgramHandle copy = BGFX_INVALID_HANDLE;
			bgfx::VertexBufferHandle triangle = BGFX_INVALID_HANDLE;
			bgfx::UniformHandle waterSampler, sceneData, cutout;
			TUNIFORM wind, landscape;
			bgfx::ShaderHandle nature = BGFX_INVALID_HANDLE;
			bgfx::ShaderHandle natureFast = BGFX_INVALID_HANDLE;
			unsigned ridgeDraws = 0, outdoorFogDraws = 0, actorCasters = 0, foliageCasters = 0;
			static constexpr uint16_t SceneVectors = 21;
			float data[SceneVectors*4] = {};
			float windStrength = 0;
			unsigned shadowDraws = 0, waterDraws = 0, windDraws = 0, frames = 0;
			FILE* stats = nullptr;
		} m_fx;

		void InitEffects()
		{
			auto& fx = m_fx;
			fx.wind.m_hUniform = CreateUniform("u_wind",1);
			// Programs are available for live switching. Targets remain lazy.
			if(m_nRenderer != bgfx::RendererType::Direct3D12)
				return;
			const char* path = getenv("TCLIENT_FX_LOG");
			if(path && *path)
				fx.stats = TFileOpen(path,"wx");
			if(fx.stats) fprintf(fx.stats,"frame,width,height,shadow_draws,water_draws,wind_draws,views,ridge_draws,exterior,outdoor_fog_draws,actor_casters,wind_casters\n");
			const auto* caps = bgfx::getCaps();
			if(caps->limits.maxTextureSize < SHADOW_SIZE[3] || caps->limits.maxTextureSamplers < 5 ||
				!bgfx::isTextureValid(0,false,1,bgfx::TextureFormat::RGBA16F,BGFX_TEXTURE_RT) ||
				!bgfx::isTextureValid(0,false,1,bgfx::TextureFormat::D32F,BGFX_TEXTURE_RT))
				return;
			fx.waterSampler = bgfx::createUniform("s_waterScene",bgfx::UniformType::Sampler);
			m_vUNIFORM.push_back(fx.waterSampler);
			fx.sceneData = CreateUniform("u_scene",Effects::SceneVectors);
			fx.cutout = CreateUniform("u_cutout",1);
			fx.landscape.m_hUniform = CreateUniform("u_landscape",3);
			fx.nature = CreateShader(g_nature_fs);
			fx.natureFast = CreateShader(g_nature_fast_fs);
			fx.shadowShader = CreateShader(g_shadow_fs);
			fx.waterShader = CreateShader(g_water_fs);
			const auto vs = CreateShader(g_screen_vs);
			fx.shade = bgfx::createProgram(vs,CreateShader(g_shade_fs));
			fx.extract = bgfx::createProgram(vs,CreateShader(g_bloom_fs));
			fx.finish = bgfx::createProgram(vs,CreateShader(g_finish_fs));
			fx.copy = bgfx::createProgram(vs,CreateShader(g_copy_fs));
			static const float verts[] = {-1,-1, 3,-1, -1,3};
			bgfx::VertexLayout layout;
			layout.begin().add(bgfx::Attrib::Position,2,bgfx::AttribType::Float).end();
			fx.triangle = bgfx::createVertexBuffer(bgfx::makeRef(verts,sizeof(verts)),layout);
			if(bgfx::isValid(fx.shade) && bgfx::isValid(fx.extract) && bgfx::isValid(fx.finish) &&
				bgfx::isValid(fx.copy) && bgfx::isValid(fx.triangle) && bgfx::isValid(fx.waterShader) &&
				bgfx::isValid(fx.shadowShader) && bgfx::isValid(fx.nature) && bgfx::isValid(fx.natureFast))
				WorldEffectsBackend() = this;
		}

		void ReleaseTargets() override
		{
			auto& fx = m_fx;
			fx.active = casters = water = false;
			auto release = [](bgfx::FrameBufferHandle& h) {
				if(bgfx::isValid(h)) bgfx::destroy(h);
				h = BGFX_INVALID_HANDLE;
			};
			release(fx.scene);
			release(fx.snapshot);
			release(fx.lit);
			release(fx.bloom);
			for(auto& pair : fx.shadows)
				for(auto& map : pair.maps)
					release(map);
			fx.shadowLevel = 0;
			fx.w = fx.h = fx.shadowSize = 0;
		}

		void ShutdownEffects()
		{
			if(WorldEffectsBackend() == this) WorldEffectsBackend() = nullptr;
			ReleaseTargets();
			auto& fx = m_fx;
			if(fx.stats) fclose(fx.stats);
			for(auto h : {fx.shade,fx.extract,fx.finish,fx.copy})
				if(bgfx::isValid(h)) bgfx::destroy(h);
			if(bgfx::isValid(fx.triangle)) bgfx::destroy(fx.triangle);
		}

		static bgfx::FrameBufferHandle SceneTarget(uint16_t w, uint16_t h)
		{
			bgfx::TextureHandle tex[] = {
				bgfx::createTexture2D(w,h,false,1,bgfx::TextureFormat::RGBA16F,BGFX_TEXTURE_RT | FX_LINEAR),
				bgfx::createTexture2D(w,h,false,1,bgfx::TextureFormat::D32F,BGFX_TEXTURE_RT | FX_POINT)
			};
			if(bgfx::isValid(tex[0]) && bgfx::isValid(tex[1]))
				return bgfx::createFrameBuffer(2,tex,true);
			for(auto t : tex) if(bgfx::isValid(t)) bgfx::destroy(t);
			return BGFX_INVALID_HANDLE;
		}

		bool EnsureTargets()
		{
			auto& fx = m_fx;
			const UINT w = m_vPRESENT.BackBufferWidth, h = m_vPRESENT.BackBufferHeight;
			const auto limit = bgfx::getCaps()->limits.maxTextureSize;
			if(w<4 || h<4 || w>limit || h>limit) return false;
			if(fx.w != w || fx.h != h)
			{
				ReleaseTargets();
				fx.w = uint16_t(w);
				fx.h = uint16_t(h);
				fx.scene = SceneTarget(fx.w,fx.h);
				fx.lit = bgfx::createFrameBuffer(fx.w,fx.h,bgfx::TextureFormat::RGBA16F,BGFX_TEXTURE_RT | FX_LINEAR);
				fx.bloom = bgfx::createFrameBuffer(fx.w/4,fx.h/4,bgfx::TextureFormat::RGBA16F,BGFX_TEXTURE_RT | FX_LINEAR);
			}
			const auto& quality = GraphicsOptions().Quality();
			const uint16_t size = SHADOW_SIZE[quality.shadows];
			// Presets can change between consecutive frames. Keep one lazy pair per
			// resolution and reuse the water target when reflections come back.
			fx.shadowLevel = quality.shadows;
			fx.shadowSize = size;
			auto& depth = fx.shadows[fx.shadowLevel].maps;
			if(size)
				for(auto& target : depth)
					if(!bgfx::isValid(target))
						target = bgfx::createFrameBuffer(size,size,bgfx::TextureFormat::D32F,BGFX_TEXTURE_RT | FX_POINT);
			if(!bgfx::isValid(fx.scene) || !bgfx::isValid(fx.lit) || !bgfx::isValid(fx.bloom) ||
				(size && (!bgfx::isValid(depth[0]) || !bgfx::isValid(depth[1]))))
			{
				ReleaseTargets();
				WorldEffectsBackend() = nullptr;
				return false;
			}
			return true;
		}

		bool BeginWorldFX(const D3DXMATRIX& cameraView, const D3DXMATRIX& projection,
			const D3DXVECTOR3& eye,
			const D3DXVECTOR3& light) override
		{
			// Remove translation before multiplying and inverting. Subtracting
			// neighbouring absolute positions loses most of the normal at map scale.
			D3DXMATRIX rotation = cameraView;
			rotation._41 = rotation._42 = rotation._43 = 0.0f;
			const D3DXMATRIX vp = rotation * projection;
			D3DXMATRIX inv;
			if(m_pRTARGET != m_pBACKBUF || m_nView + 20 >= MAX_VIEWS ||
				!D3DXMatrixInverse(&inv,nullptr,&vp) || !EnsureTargets())
				return false;
			auto& fx = m_fx;
			fx.actorCasters = fx.foliageCasters = 0;
			fx.outdoorFogDraws = fx.ridgeDraws = fx.shadowDraws = fx.windDraws = fx.waterDraws = 0;
			exterior = distant = false;
			fogColor = 0;
			fx.active = true;
			fx.prelit = false;
			casters = water = false;
			plantHeight = 0;
			MatrixRows(inv,fx.data,4);
			MatrixRows(vp,fx.data+60,4);
			D3DXVECTOR3 sun = light;
			if(sun.y < 0.05f) sun = D3DXVECTOR3(-0.45f,0.82f,0.33f);
			D3DXVec3Normalize(&sun,&sun);
			SetVec4(fx.data+48,1.0f/fx.w,1.0f/fx.h,fx.shadowSize ? 1.0f/fx.shadowSize : 0.0f,1.0f);
			SetVec4(fx.data+52,eye.x,eye.y,eye.z,(GetTickCount()%628319u)*0.001f);
			SetVec4(fx.data+56,sun.x,sun.y,sun.z,projection._22*fx.h*0.5f);

			const auto& options = GraphicsOptions();
			const auto& quality = options.Quality();
			static constexpr float aoSamples[] = {0, 4, 7, 10};
			static constexpr float reflectionSteps[] = {0, 8, 16};
			static constexpr float wind[] = {0, 0.55f, 1.0f, 1.5f};
			SetVec4(fx.data+76, quality.shadows ? 1.0f : 0.0f, aoSamples[quality.occlusion],
				quality.bloom * 0.01f, float(quality.fxaa));
			SetVec4(fx.data+80, reflectionSteps[quality.water], options.exposure * 0.01f, float(quality.distance), 0);
			fx.windStrength = wind[quality.wind];

			// Two concentric camera splits. Snap the light-space center to the
			// shadow texel grid so small camera translations do not crawl.
			const D3DXVECTOR3 up = sun.y > 0.98f ? D3DXVECTOR3(0,0,1) : D3DXVECTOR3(0,1,0);
			const D3DXVECTOR3 origin(0,0,0), forward = -sun;
			for(int i=0; fx.data[76] > 0 && i<2; ++i)
			{
				const float width = i ? 2.0f * quality.distance + 8.0f : 44.0f;
				const float step = width/fx.shadowSize;
				D3DXMATRIX view, proj;
				D3DXVECTOR3 center;
				D3DXMatrixLookAtLH(&view,&origin,&forward,&up);
				D3DXVec3TransformCoord(&center,&eye,&view);
				view._41 = -floorf(center.x/step+0.5f)*step;
				view._42 = -floorf(center.y/step+0.5f)*step;
				view._43 = 140.0f-center.z;
				D3DXMatrixOrthoLH(&proj,width,width,0.0f,280.0f);
				MatrixRows(view*proj,fx.data+16+i*16,4);
				const D3DVIEWPORT9 rect = {0,0,fx.shadowSize,fx.shadowSize,0,1};
				fx.shadowView[i] = OpenView(rect,TRUE,fx.shadows[fx.shadowLevel].maps[i]);
				bgfx::setViewClear(fx.shadowView[i],BGFX_CLEAR_DEPTH,0,1.0f);
				bgfx::touch(fx.shadowView[i]);
			}
			// Light draws execute first although submitted after their scene draws.
			// Force the first camera draw to re-establish shared constant registers.
			for(auto* u : {&m_vWORLDU,&m_vVIEWPROJU,&m_vVSU,&m_vTEXXFORMU,&fx.wind})
				u->m_vSENT.clear();
			m_bWorldDirty = m_bCameraDirty = m_bTexDirty = TRUE;
			const D3DVIEWPORT9 rect = {0,0,fx.w,fx.h,0,1};
			const auto id = OpenView(rect,TRUE,fx.scene);
			bgfx::setViewClear(id,BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,0x000000ff,1.0f);
			bgfx::touch(id);
			m_bViewDirty = TRUE;
			return true;
		}

		void SubmitCascades(DWORD shader, uint64_t state, const float* wind, bool cutout, bool actor)
		{
			auto& fx = m_fx;
			const auto program = GetProgram(shader | PROGRAM_SHADOW);
			if(!bgfx::isValid(program)) { bgfx::discard(); return; }
			// Soft alpha fringes must not cast a fully opaque rectangular shadow.
			const float ref = float(m_vRS[D3DRS_ALPHAREF]&255)/255.0f;
			float alpha[] = {cutout ? fmaxf(0.35f,ref) : -1.0f,-1.0f,0,0};
			if(actor && cutout)
			{
				// Character stage 0 modulates texture alpha by diffuse or a constant.
				alpha[0] = float(m_vRS[D3DRS_ALPHAREF]&255);
				alpha[1] = m_vTSS[0][D3DTSS_ALPHAARG2] == D3DTA_CONSTANT ?
					float(m_vTSS[0][D3DTSS_CONSTANT] >> 24) / 255.0f :
					(m_vRS[D3DRS_LIGHTING] ? m_vMATERIAL.Diffuse.a : 1.0f);
				alpha[2] = DWToFloat(m_vSAMP[0][D3DSAMP_MIPMAPLODBIAS]);
				alpha[3] = m_vRS[D3DRS_ALPHAFUNC] == D3DCMP_GREATER ? 1.0f : 0.0f;
			}
			// Geometry and textures are retained across these draws. Each ordered
			// shadow view must get its own complete position and alpha-test inputs.
			bgfx::setUniform(m_vWORLDU.m_hUniform,m_vPackedWorld,
				uint16_t((shader & 3) == 2 ? m_nWorldSent*3 : 3));
			float shadowVS[VS_PARAMS * 4];
			memcpy(shadowVS,m_vVSU.m_vSENT.data(),sizeof(shadowVS));
			shadowVS[7*4+3] = 1.0f;
			bgfx::setUniform(m_vVSU.m_hUniform,shadowVS,VS_PARAMS);
			bgfx::setUniform(m_vTEXXFORMU.m_hUniform,m_vTEXXFORMU.m_vSENT.data(),16);
			bgfx::setUniform(fx.wind.m_hUniform,wind);
			bgfx::setUniform(fx.cutout,alpha);
			for(int i=0; i<2; ++i)
			{
				bgfx::setUniform(m_vVIEWPROJU.m_hUniform,fx.data+16+i*16,4);
				bgfx::setState(BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS | (state & BGFX_STATE_PT_MASK));
				bgfx::submit(fx.shadowView[i],program,0,i ? BGFX_DISCARD_ALL : BGFX_DISCARD_NONE);
				++fx.shadowDraws;
			}
		}

		void ScreenPass(bgfx::FrameBufferHandle target, bgfx::ProgramHandle program, uint16_t w, uint16_t h)
		{
			const D3DVIEWPORT9 rect = {0,0,w,h,0,1};
			const auto id = OpenView(rect,FALSE,target);
			bgfx::setVertexBuffer(0,m_fx.triangle);
			bgfx::setUniform(m_fx.sceneData,m_fx.data,Effects::SceneVectors);
			bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
			bgfx::submit(id,program);
			m_bViewDirty = TRUE;
		}

		void BindScene()
		{
			bgfx::setTexture(0,m_hSAMPLER[0],bgfx::getTexture(m_fx.scene,0),FX_LINEAR);
			bgfx::setTexture(1,m_hSAMPLER[1],bgfx::getTexture(m_fx.scene,1),FX_POINT);
		}

		void EndDistant() override
		{
			// The horizon uses its own near and far planes. Keep the color,
			// discard its depth before rendering the playable world and SSAO.
			distant = false;
			if(m_fx.ridgeDraws)
				Clear(0,nullptr,D3DCLEAR_ZBUFFER,0,1.0f,0);
		}

		void SetLandscape(float material)
		{
			float params[12];
			const float* eye = m_fx.data + 52;
			const float* sun = m_fx.data + 56;
			SetVec4(params,eye[0],eye[1],eye[2],material);
			SetVec4(params+4,sun[0],sun[1],sun[2],exterior ? 1.0f : 0.0f);
			ColorToVec4(fogColor,params+8);
			SendUniform(m_fx.landscape,params,3);
		}

		// Modes in u_scene[12].w: 1 = normal linear lighting, 2 = water
		// snapshot in display space with eye distance, 3 = linear resolve.
		void LightWorld(bgfx::FrameBufferHandle target, bool snapshot)
		{
			auto& fx = m_fx;
			fx.data[51] = snapshot ? 2.0f : 1.0f;
			SetLandscape(0.0f);
			BindScene();
			for(int i=0; i<2; ++i)
				bgfx::setTexture(uint8_t(i+2),m_hSAMPLER[i+2],fx.shadowSize ?
					bgfx::getTexture(fx.shadows[fx.shadowLevel].maps[i]) : bgfx::getTexture(fx.scene,1),FX_POINT);
			ScreenPass(target,fx.shade,fx.w,fx.h);
		}

		void SnapshotWater() override
		{
			auto& fx = m_fx;
			if(fx.data[80] <= 0) return;
			if(!bgfx::isValid(fx.snapshot))
				fx.snapshot = bgfx::createFrameBuffer(fx.w,fx.h,bgfx::TextureFormat::RGBA16F,BGFX_TEXTURE_RT | FX_LINEAR);
			if(!bgfx::isValid(fx.snapshot)) return;
			// Light the opaque geometry exactly once, before refraction shifts
			// the silhouette. RGB copy preserves the original depth attachment.
			LightWorld(fx.snapshot,true);
			bgfx::setTexture(0,m_hSAMPLER[0],bgfx::getTexture(fx.snapshot),FX_LINEAR);
			ScreenPass(fx.scene,fx.copy,fx.w,fx.h);
			fx.prelit = water = true;
		}

		void FinishWorldFX() override
		{
			auto& fx = m_fx;
			fx.active = casters = water = false;
			if(fx.prelit)
			{
				fx.data[51] = 3.0f;
				bgfx::setTexture(0,m_hSAMPLER[0],bgfx::getTexture(fx.scene),FX_LINEAR);
				ScreenPass(fx.lit,fx.copy,fx.w,fx.h);
			}
			else
				LightWorld(fx.lit,false);
			if(fx.data[78] > 0)
			{
				bgfx::setTexture(0,m_hSAMPLER[0],bgfx::getTexture(fx.lit),FX_LINEAR);
				ScreenPass(fx.bloom,fx.extract,fx.w/4,fx.h/4);
			}
			bgfx::setTexture(0,m_hSAMPLER[0],bgfx::getTexture(fx.lit),FX_LINEAR);
			bgfx::setTexture(1,m_hSAMPLER[1],bgfx::getTexture(fx.bloom),FX_LINEAR);
			ScreenPass(BGFX_INVALID_HANDLE,fx.finish,fx.w,fx.h);
			if(fx.stats && (++fx.frames == 1 || fx.frames%120 == 0))
			{
				fprintf(fx.stats,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",fx.frames,unsigned(fx.w),unsigned(fx.h),
					fx.shadowDraws,fx.waterDraws,fx.windDraws,unsigned(m_nView+1),fx.ridgeDraws,unsigned(exterior),fx.outdoorFogDraws,
					fx.actorCasters,fx.foliageCasters);
				fflush(fx.stats);
			}
		}
