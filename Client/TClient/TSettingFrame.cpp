#include "stdafx.h"
#include "TSettingFrame.h"
#include "TClientGame.h"
#include "TClientWnd.h"
#include "TClient.h"
#include "TWorldEffects.h"

CTSettingFrame::CTSettingFrame(TComponent* pParent, FRAMEDESC_SHAREDPTR pDesc, DWORD dwInnerPosID)
: CTFrameGroupBase(pParent, pDesc, dwInnerPosID)
{
	m_pBTN_SHOW_CAUTION15 = (TButton*) FindKid(ID_CTRLINST_BTN_SHOW_CAUTION15);

	if( !CTNationOption::KOR || !m_pBTN_SHOW_CAUTION15 )
	{
		TComponent *pText_Aution15 = FindKid(ID_CTRLINST_TEXT_SHOW_CAUTION15);

		if(m_pBTN_SHOW_CAUTION15)
		{
			RemoveKid(m_pBTN_SHOW_CAUTION15);

			delete m_pBTN_SHOW_CAUTION15;
			m_pBTN_SHOW_CAUTION15 = NULL;
		}

		if(pText_Aution15)
		{
			RemoveKid(pText_Aution15);
			delete pText_Aution15;
		}
	}
	else
		m_pBTN_SHOW_CAUTION15->m_bHitTestType = HITTEST_TYPE_RECT;

	UpdateUI();
}

CTSettingFrame::~CTSettingFrame()
{
}

void CTSettingFrame::OnLButtonDown(UINT nFlags, CPoint pt)
{
	CTFrameGroupBase::OnLButtonDown(nFlags, pt);
	if( m_pBTN_SHOW_CAUTION15 )
	{
		CTClientGame::m_vTOPTION.m_bShowCaution15 = m_pBTN_SHOW_CAUTION15->IsStateDown() ? TRUE : FALSE;

		CTGaugePannel* pTGAUGE = static_cast<CTGaugePannel*>( CTClientGame::GetInstance()->GetFrame( TFRAME_GAUGE ) );
		if( CTClientGame::m_vTOPTION.m_bShowCaution15 )
			pTGAUGE->AttachCaution15();
		else
			pTGAUGE->DettachCaution15();
	}
}

void CTSettingFrame::RequestInfo()
{
	CTFrameGroupBase::RequestInfo();
	// The older reset also changes gameplay options and clears chat.
	if(m_legacyReset)
		m_legacyReset->ShowComponent(IsVisible() && (IsSelect(TSETTING_FRAME_GAME) || IsSelect(TSETTING_FRAME_SYSTEM)));
}

void CTSettingFrame::UpdateUI()
{
	if( m_pBTN_SHOW_CAUTION15 )
		m_pBTN_SHOW_CAUTION15->Select( CTClientGame::m_vTOPTION.m_bShowCaution15 ? TRUE : FALSE);
}

namespace
{
	using Options = TGraphicsOptions;
	constexpr unsigned limits[] = {0, 30, 60, 75, 90, 120, 144, 165, 180, 240, 360};
	constexpr unsigned distances[] = {32, 52, 76};
	constexpr const char* section = "Graphics";

	template<size_t N>
	unsigned readChoice(const char* key, const unsigned (&values)[N], unsigned fallback)
	{
		const auto value = theApp.GetProfileInt(section, key, fallback);
		for(auto candidate : values)
			if(value == candidate) return value;
		return fallback;
	}

	template<size_t N>
	unsigned stepChoice(unsigned value, const unsigned (&values)[N], bool forward)
	{
		for(size_t i=0; i<N; ++i)
			if(value == values[i]) return values[(i + (forward ? 1 : N-1)) % N];
		return values[0];
	}

	void clearCommands(TButton* button)
	{
		for(auto& command : button->m_menu) command = TCML_ID_NULL;
		button->m_strTooltip.Empty();
		button->m_bHitTestType = HITTEST_TYPE_RECT;
	}

	void resizeButton(TButton* button, int width)
	{
		CSize size;
		button->GetComponentSize(&size);
		button->m_bHitTestType = HITTEST_TYPE_RECT;
		for(auto it=button->GetFirstKidsFinder(); !button->EndOfKids(it); )
		{
			auto* image = button->GetNextKid(it);
			image->m_bNoHIT = TRUE;
			image->SetScale(float(width)/size.cx, 1.0f, TRUE);
			image->SetComponentSize(CSize(width, size.cy));
		}
		button->SetComponentSize(CSize(width, size.cy));
	}

	enum Row { Device, DirectX, Mode, Profile, VSync, Limit, Shadows, Distance, Occlusion, Water, Wind, ObjectShadow, AA,
		Bloom, Exposure, Defaults, RowCount };

	// These coordinates match the recessed rows in ID_FRAME_SYSTEM_SETTING.
	struct RowInfo { int y; const char *label, *hint, *detail; };
	constexpr RowInfo rows[] = {
		{16, "Za\370\355zen\355", "CPU pou\236\355v\341 pomalej\232\355 WARP.", "Zm\354na plat\355 po restartu."},
		{16, "DirectX", "DirectX 11 pou\236\355v\341 klasiku.", "Zm\354na plat\355 po restartu."},
		{41, "Re\236im grafiky", "Modern\355 re\236im vy\236aduje", "Direct3D 12."},
		{41, "Profil", "Zm\354n\355 kvalitu efekt\371.", "Zachov\341 expozici a limit FPS."},
		{66, "VSync", "Synchronizace s monitorem.", "Zm\354na plat\355 po restartu."},
		{66, "Limit FPS", "Omez\355 po\350et sn\355mk\371", "za sekundu i v nab\355dk\341ch."},
		{97, "St\355ny CSM", "Vy\232\232\355 kvalita vykresl\355", "jemn\354j\232\355 okraje st\355n\371."},
		{127, "Dosah st\355n\371", "Ur\350uje, jak daleko od kamery", "jsou vid\354t dynamick\351 st\355ny."},
		{156, "St\355nov\341n\355 SSAO", "Ztmav\355 kouty a m\355sta,", "kde se povrchy dot\375kaj\355."},
		{185, "Kvalita vody", "N\355zk\341 pou\236\355v\341 p\371vodn\355 vodu.", "Vy\232\232\355 p\370id\341 odrazy a lom."},
		{215, "V\355tr v list\355", "M\354n\355 s\355lu pohybu list\355", "a tr\341vy ve v\354tru."},
		{243, "St\355n postav", "St\355n pod postavou mimo CSM.", "Z\341vis\355 i na \372rovni detail\371."},
		{243, "Vyhlazov\341n\355", "Vyhlazen\355 hran", "objekt\371 a postav."},
		{272, "Z\341\370e", "Nastav\355 z\341\370i kolem sv\354tel.", "Na nule se efekt vypne."},
		{301, "Expozice", "Uprav\355 jas sc\351ny.", "Nab\355dky z\371stanou stejn\351."},
		{330, "V\375choz\355 volby", "Obnov\355 grafiku a limit FPS.", "Vlastn\355 profil z\371stane ulo\236en."}
	};
	static_assert(_countof(rows) == RowCount);

	unsigned advance(unsigned value, unsigned count, bool forward)
	{
		return (value + (forward ? 1 : count-1)) % count;
	}

	unsigned bounded(const char* key, unsigned fallback, unsigned maximum, unsigned minimum = 0)
	{
		const auto v = theApp.GetProfileInt(section, key, fallback);
		return v >= minimum && v <= maximum ? v : fallback;
	}

	// Save just the changed fields. Dragging a slider only writes on release.
	void saveChanges(const Options& before)
	{
		const auto& now = GraphicsOptions();
		auto save = [](const char* key, unsigned oldValue, unsigned value)
		{
			if(value != oldValue) theApp.WriteProfileInt(section, key, value);
		};
		save("Modern", before.modern, now.modern);
		save("FPS", before.fps, now.fps);
		save("Exposure", before.exposure, now.exposure);
		const auto& a = before.custom;
		const auto& b = now.custom;
		save("ShadowQuality", a.shadows, b.shadows);
		save("ShadowDistance", a.distance, b.distance);
		save("AOQuality", a.occlusion, b.occlusion);
		save("WaterQuality", a.water, b.water);
		save("WindLevel", a.wind, b.wind);
		save("FXAA", a.aa, b.aa);
		save("Glow", a.bloom, b.bloom);
		save("Profile", before.profile, now.profile);
	}

	class CTOptionsPage : public ITInnerFrame
	{
	protected:
		FRAMEDESC_SHAREDPTR labelDesc, buttonDesc, sliderDesc;

		CTOptionsPage(TComponent* parent, FRAMEDESC_SHAREDPTR desc, UINT id)
			: ITInnerFrame(parent, desc, id)
		{
			// Reuse the native skin without inheriting System commands.
			labelDesc = FindKid(ID_CTRLINST_TXT_7)->m_pDESC.lock();
			buttonDesc = FindKid(ID_CTRLINST_BTN_RESOLUTION)->m_pDESC.lock();
			sliderDesc = FindKid(ID_CTRLINST_OBJ_RANGE)->m_pDESC.lock();
			while(!EndOfKids(GetFirstKidsFinder()))
			{
				auto it = GetFirstKidsFinder();
				auto* kid = GetNextKid(it);
				RemoveKid(kid);
				delete kid;
			}
		}

		TComponent* text(FRAMEDESC_SHAREDPTR desc, int x, int y, int width, const char* value)
		{
			auto* label = new TComponent(this, desc);
			label->m_id = GetUniqueID();
			label->SetComponentSize(CSize(width,16));
			label->MoveComponent(CPoint(x,y));
			label->m_strText = value;
			label->m_strTooltip.Empty();
			label->m_bNoHIT = TRUE;
			AddKid(label);
			return label;
		}

		// Cover the inactive check boxes and tracks baked into the System skin.
		void backdrop(int x, int y, int width)
		{
			auto* strip = makeButton(y);
			strip->m_bNoHIT = TRUE;
			strip->m_strText.Empty();
			resizeButton(strip,width);
			strip->MoveComponent(CPoint(x,y-5));
		}

		TButton* makeButton(int y, bool left = false)
		{
			auto* button = new TButton(this, buttonDesc);
			clearCommands(button);
			button->m_id = GetUniqueID();
			button->MoveComponent(CPoint(left ? 7 : 136, y-5));
			if(left) resizeButton(button, 124);
			AddKid(button);
			return button;
		}
	};

	class CTGraphicsSettingFrame final : public CTOptionsPage
	{
		TComponent* labels[RowCount] = {};
		TButton* buttons[RowCount] = {};
		TComponent* arrows[Bloom][2] = {};
		TScroll* sliders[2] = {};
		TComponent* hints[2] = {};
		int dragging = -1;
		Options beforeDrag;

		void hint(int row)
		{
			if(!hints[0]) return;
			const auto& device = GraphicsDevice();
			auto* d3d = CTClientGame::GetInstance()->GetDevice();
			const bool pending = device.Pending() || (d3d && d3d->m_option.m_dwPresentationInterval != d3d->m_vPRESENT.PresentationInterval);
			if(row < 0 || (device.Pending() && (row == Device || row == DirectX)))
			{
				if(device.activeDX)
					hints[0]->m_strText.Format("B\354\236\355 %s / DirectX %u", device.activeCPU ? "CPU" : "GPU", device.activeDX);
				else hints[0]->m_strText = "B\354\236\355 jin\351 rozhran\355";
				hints[1]->m_strText = pending ? "Zm\354na \350ek\341 na restart" : "N\341pov\354da pod my\232\355";
				return;
			}
			hints[0]->m_strText = rows[row].hint;
			hints[1]->m_strText = rows[row].detail;
		}

		static bool isLeft(int i) { return i == Device || i == Mode || i == VSync || i == ObjectShadow; }
		static bool hasArrows(int i) { return i < Bloom && i != VSync && i != ObjectShadow && i != AA; }

		int rowAt(CPoint pt)
		{
			// Child coordinates are relative to the inner settings panel.
			buttons[Device]->ScreenToComponent(&pt);
			if(pt.x >= 6 && pt.x < 294)
				for(int i=0; i<RowCount; ++i)
					if(pt.y >= rows[i].y-5 && pt.y < rows[i].y+19)
						return isLeft(i) && pt.x >= 134 ? i+1 : i;
			return -1;
		}

		void updateSlider(CPoint pt)
		{
			auto* slider = sliders[dragging-Bloom];
			CRect rect;
			slider->GetComponentRect(&rect);
			slider->ComponentToScreen(&rect);
			const int x = pt.x <= rect.left ? 0 : pt.x >= rect.right ? rect.Width() : pt.x-rect.left;
			const unsigned steps = dragging == Bloom ? 30 : 20;
			const unsigned pos = (x*steps + rect.Width()/2) / rect.Width();
			auto& options = GraphicsOptions();
			if(dragging == Bloom)
			{
				if(options.Quality().bloom == pos*5) return;
				options.Edit().bloom = pos*5;
			}
			else
			{
				if(options.exposure == 50+pos*5) return;
				options.exposure = 50+pos*5;
			}
			RequestInfo();
		}

		void finishDrag()
		{
			if(dragging < 0) return;
			dragging = -1;
			saveChanges(beforeDrag);
		}

	public:
		CTGraphicsSettingFrame(TComponent* parent, FRAMEDESC_SHAREDPTR desc)
			: CTOptionsPage(parent, desc, TSETTING_FRAME_GRAPHICS)
		{
			for(int i=0; i<RowCount; ++i)
			{
				const int y = rows[i].y;
				if(i >= Shadows && i != ObjectShadow && i != AA) labels[i] = text(labelDesc, 10, y, 118, rows[i].label);
				if(i == Bloom || i == Exposure)
				{
					backdrop(276,y,18);
					auto* slider = sliders[i-Bloom] = new TScroll(this, sliderDesc);
					slider->m_id = GetUniqueID();
					slider->SetScrollType(FALSE);
					slider->MoveComponent(CPoint(141, y+1));
					slider->m_bHitTestType = HITTEST_TYPE_RECT;
					AddKid(slider);
					continue;
				}
				const bool left = isLeft(i);
				buttons[i] = makeButton(y,left);
				if(hasArrows(i))
				{
					// Keep the arrows fixed even when the value changes width.
					arrows[i][0] = text(labelDesc, left ? 8 : 138, y, 20, "<");
					arrows[i][1] = text(labelDesc, left ? 110 : 270, y, 20, ">");
				}
			}
			if(!parent->FindKid(ID_CTRLINST_BTN_SHOW_CAUTION15))
			{
				hints[0] = text(labelDesc,8,362,282,"");
				hints[1] = text(labelDesc,8,377,282,"");
				for(auto* line : hints) line->SetTextClr(0xFFDBCCAE);
				hint(-1);
			}
			ShowComponent(FALSE);
		}

		void ResetInfo() override { RequestInfo(); }
		void ShowComponent(BOOL visible) override
		{
			if(!visible) finishDrag();
			ITInnerFrame::ShowComponent(visible);
			if(visible) hint(-1);
		}

		void RequestInfo() override
		{
			const auto& o = GraphicsOptions();
			const auto& q = o.Quality();
			const bool supported = WorldEffectsBackend() != nullptr;
			const bool active = supported && o.modern;
			static const char* profiles[] = {"N\355zk\375","St\370edn\355","Vysok\375","Ultra","Vlastn\355"};
			static const char* levels[] = {"Vypnuto","N\355zk\341","St\370edn\355","Vysok\341"};
			static const char* winds[] = {"Vypnuto","Slab\375","Norm\341ln\355","Siln\375"};
			static const char* ranges[] = {"Kr\341tk\375","St\370edn\355","Dlouh\375"};
			const auto& device = GraphicsDevice();
			buttons[Device]->m_strText = device.selectedCPU ? "CPU (WARP)" : "GPU";
			if(device.selectedDX) buttons[DirectX]->m_strText.Format("DirectX %u",device.selectedDX);
			else buttons[DirectX]->m_strText = "Jin\351 API";
			buttons[Mode]->m_strText = active ? "Modern\355" : "Klasick\375";
			buttons[Profile]->m_strText.Format("Profil %s",profiles[o.profile]);
			const auto& deviceOptions = CTClientGame::GetInstance()->GetDevice()->m_option;
			buttons[VSync]->m_strText = deviceOptions.m_dwPresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ?
				"VSync vyp." : "VSync zap.";
			buttons[ObjectShadow]->m_strText = CTClientGame::m_vTOPTION.m_bObjSHADOW ?
				"St\355n postav zap." : "St\355n postav vyp.";
			if(o.fps) buttons[Limit]->m_strText.Format("%u FPS",o.fps);
			else buttons[Limit]->m_strText = "Bez limitu";
			buttons[Shadows]->m_strText = levels[q.shadows];
			buttons[Distance]->m_strText = ranges[q.distance == 32 ? 0 : q.distance == 52 ? 1 : 2];
			buttons[Occlusion]->m_strText = levels[q.occlusion];
			buttons[Water]->m_strText = levels[q.water+1];
			buttons[Wind]->m_strText = winds[q.wind];
			buttons[AA]->m_strText = q.aa == 2 ? "SMAA 1x" : q.aa ? "FXAA" : "AA vyp.";
			labels[Bloom]->m_strText.Format("Z\341\370e  %u %%",q.bloom);
			labels[Exposure]->m_strText.Format("Expozice %u%%",o.exposure);
			sliders[0]->SetScrollPos(30,q.bloom/5);
			sliders[1]->SetScrollPos(20,(o.exposure-50)/5);
			buttons[Defaults]->m_strText = "Obnovit grafiku";
			for(int i=0; i<RowCount; ++i)
			{
				const bool enabled = i == Mode ? supported : i == Device || i == DirectX || i == Limit || i == Defaults ||
					i == VSync || i == ObjectShadow ||
					(active && (i != Distance || q.shadows));
				if(labels[i]) labels[i]->SetTextClr(enabled ? 0xFFFFEF87 : 0xFF948E84);
				if(buttons[i])
				{
					buttons[i]->EnableComponent(enabled);
					buttons[i]->SetTextClr(enabled ? 0xFFFFFFFF : 0xFF948E84);
				}
				else sliders[i-Bloom]->EnableComponent(enabled);
				if(hasArrows(i))
					for(auto* arrow : arrows[i]) arrow->SetTextClr(enabled ? 0xFFEED195 : 0xFF796F63);
			}
		}

		void OnMouseMove(UINT flags, CPoint pt) override
		{
			if(!CanProcess()) return;
			ITInnerFrame::OnMouseMove(flags,pt);
			hint(dragging >= 0 ? dragging : rowAt(pt));
			if(dragging >= 0) updateSlider(pt);
		}

		void OnLButtonUp(UINT flags, CPoint pt) override
		{
			finishDrag();
			ITInnerFrame::OnLButtonUp(flags,pt);
		}

		void OnLButtonDown(UINT flags, CPoint pt) override
		{
			if(!CanProcess()) return;
			finishDrag();
			const int row = rowAt(pt);
			if(row < 0) return;
			auto& o = GraphicsOptions();
			if(row == Bloom || row == Exposure)
			{
				// Accept the entire track and preview without writing on every move.
				CPoint local = pt;
				labels[row]->ScreenToComponent(&local);
				if(local.x < 136 || !sliders[row-Bloom]->CanProcess()) return;
				dragging = row;
				beforeDrag = o;
				updateSlider(pt);
				return;
			}
			auto* button = buttons[row];
			if(!button->CanProcess() || !button->HitTest(pt)) return;
			ITInnerFrame::OnLButtonDown(flags,pt);
			CRect rect;
			button->GetComponentRect(&rect);
			button->ComponentToScreen(&rect);
			const bool next = pt.x >= rect.CenterPoint().x;
			const auto before = o;
			switch(row)
			{
			case Device:
			case DirectX:
			{
				auto& device = GraphicsDevice();
				if(row == Device)
				{
					device.selectedCPU = !device.selectedCPU;
					if(!device.selectedDX) device.selectedDX = 12;
				}
				else device.selectedDX = device.selectedDX == 12 ? 11 : 12;
				const char* name = device.selectedCPU ?
					(device.selectedDX == 11 ? "WARP11" : "WARP12") :
					(device.selectedDX == 11 ? "D3D11" : "D3D12");
				theApp.WriteProfileString("Settings","BGFXRenderer",name);
				hint(-1);
				break;
			}
			case VSync:
			{
				auto& interval = CTClientGame::GetInstance()->GetDevice()->m_option.m_dwPresentationInterval;
				interval = interval == D3DPRESENT_INTERVAL_IMMEDIATE ? 1u : D3DPRESENT_INTERVAL_IMMEDIATE;
				theApp.WriteProfileInt("Settings","PresentationInterval",static_cast<int>(interval));
				break;
			}
			case ObjectShadow:
			{
				auto& shadow = CTClientGame::m_vTOPTION.m_bObjSHADOW;
				shadow = !shadow;
				theApp.WriteProfileInt("Settings","ObjSHADOW",shadow);
				break;
			}
			case Mode: o.modern = !o.modern; break;
			case Profile: o.profile = advance(o.profile,Options::Count,next); break;
			case Limit: o.fps = stepChoice(o.fps,limits,next); break;
			case Defaults:
				o.profile = Options::Ultra;
				o.modern = WorldEffectsBackend() != nullptr;
				o.fps = 0;
				o.exposure = 100;
				break;
			default:
				auto& q = o.Edit();
				switch(row)
				{
				case Shadows: q.shadows = advance(q.shadows,4,next); break;
				case Distance: q.distance = stepChoice(q.distance,distances,next); break;
				case Occlusion: q.occlusion = advance(q.occlusion,4,next); break;
				case Water: q.water = advance(q.water,3,next); break;
				case Wind: q.wind = advance(q.wind,4,next); break;
				case AA: q.aa = advance(q.aa,3,next); break;
				}
			}
			saveChanges(before);
			RequestInfo();
		}
	};
	class CTInterfaceSettingFrame final : public CTOptionsPage
	{
		enum Control { Group, Near, Ratio, Face, Size, Smooth, FontDefault, FontSave,
			Confirm, Chat, Panels, Count };
		TButton* buttons[Count] = {};
		TComponent* labels[Count] = {};
		TComponent* arrows[Smooth][2] = {};
		TComponent* preview;
		TComponent* status;
		CFont sampleFont;
		CGDIFont sampleStyle;
		LOGFONT original = {};
		CString face;
		unsigned size = 100;
		bool smooth = true;
		bool dirty = false;
		int pending = -1;

		void loadFont()
		{
			face = theApp.GetProfileString("Settings","Font","");
			size = theApp.GetProfileInt("Settings","FontSize",100);
			if(size < 50 || size > 200) size = 100;
			smooth = theApp.GetProfileString("Settings","FontQuality","ANTIALIASED_QUALITY") != "NONANTIALIASED_QUALITY";
			dirty = false;
			updateSample();
		}

		void updateSample()
		{
			LOGFONT lf = original;
			if(!face.IsEmpty()) _tcsncpy_s(lf.lfFaceName, (LPCSTR)face, _TRUNCATE);
			lf.lfHeight = original.lfHeight * int(size) / 100;
			lf.lfQuality = smooth ? ANTIALIASED_QUALITY : 3;
			sampleFont.DeleteObject();
			if(sampleFont.CreateFontIndirect(&lf))
			{
				sampleStyle.m_pFont = &sampleFont;
				sampleStyle.m_clr = 0xFFFFFFFF;
				preview->SetFont(&sampleStyle, nullptr);
				preview->m_bNeedUpdateTextSetting = TRUE;
			}
			else
			{
				dirty = false;
				status->m_strText = "P\355smo nelze zobrazit.";
			}
		}

		void editFont(int i, bool next)
		{
			static const char* faces[] = {"","Arial","Tahoma","Verdana","Segoe UI"};
			static constexpr unsigned sizes[] = {90,100,110,120};
			switch(i)
			{
			case Face:
			{
				unsigned current = 0;
				while(current < _countof(faces) && face.CompareNoCase(faces[current])) ++current;
				face = faces[current == _countof(faces) ? 0 : advance(current,_countof(faces),next)];
				break;
			}
			case Size: size = stepChoice(size,sizes,next); break;
			case Smooth: smooth = !smooth; break;
			case FontDefault: face.Empty(); size = 100; smooth = true; break;
			case FontSave:
				theApp.WriteProfileString("Settings","Font",face);
				theApp.WriteProfileInt("Settings","FontSize",size);
				theApp.WriteProfileString("Settings","FontQuality",smooth ? "ANTIALIASED_QUALITY" : "NONANTIALIASED_QUALITY");
				dirty = false;
				status->m_strText = "Ulo\236eno pro p\370\355\232t\355 spu\232t\354n\355.";
				return;
			}
			dirty = true;
			status->m_strText = "Ulo\236 p\355smo pro p\370\355\232t\355 spu\232t\354n\355 hry.";
			updateSample();
		}

		void editGrouping(int i, bool next)
		{
			using Game = CTClientGame;
			if(i == Group)
			{
				Game::m_bGroupMonNames = !Game::m_bGroupMonNames;
				theApp.WriteProfileInt("Settings","GroupMonNames",Game::m_bGroupMonNames);
				return;
			}
			static constexpr unsigned nearSteps[] = {0,5,10,15,20,25,30,40,50,75,100};
			static constexpr unsigned ratioSteps[] = {10,20,25,30,40,50,60,70,75,80,90,100};
			CString value;
			if(i == Near)
			{
				const float nearValue = Game::m_fGroupMonNamesNear;
				unsigned distance = stepChoice(nearValue >= 0 && nearValue <= 100 ? unsigned(nearValue+0.5f) : 20u,nearSteps,next);
				Game::m_fGroupMonNamesNear = float(distance);
				value.Format("%u.0",distance);
				theApp.WriteProfileString("Settings","GroupMonNamesNear",value);
			}
			else
			{
				const float ratio = Game::m_fGroupMonNamesRatio;
				unsigned percent = stepChoice(ratio >= 0 && ratio <= 1 ? unsigned(ratio*100+0.5f) : 50u,ratioSteps,next);
				Game::m_fGroupMonNamesRatio = percent/100.0f;
				value.Format("%u.%02u",percent/100,percent%100);
				theApp.WriteProfileString("Settings","GroupMonNamesRatio",value);
			}
		}

	public:
		CTInterfaceSettingFrame(TComponent* parent, FRAMEDESC_SHAREDPTR desc)
			: CTOptionsPage(parent, desc, TSETTING_FRAME_INTERFACE)
		{
			static constexpr int y[] = {16,41,66,97,127,156,215,215,272,301,330};
			static const char* names[] = {"Seskupit jm\351na","Od vzd\341lenosti","S\355la seskupen\355",
				"P\355smo","Velikost p\355sma","Vyhlazov\341n\355",nullptr,nullptr,"Rozlo\236en\355","Okna a filtry","Pozice panel\371"};
			for(int i=0; i<Count; ++i)
			{
				if(i <= Ratio) backdrop(7,y[i],124);
				if(names[i]) labels[i] = text(labelDesc,8,y[i],118,names[i]);
				buttons[i] = makeButton(y[i],i == FontDefault);
				if(i >= Near && i < Smooth)
				{
					arrows[i][0] = text(labelDesc,138,y[i],20,"<");
					arrows[i][1] = text(labelDesc,270,y[i],20,">");
				}
			}
			buttons[FontDefault]->m_strText = "V\375choz\355 p\355smo";
			buttons[FontSave]->m_strText = "Ulo\236it p\355smo";
			text(labelDesc,8,185,118,"N\341hled");
			backdrop(136,185,158);
			preview = text(labelDesc,135,184,158,"\216lu\235ou\350k\375 k\371\362");
			original = preview->GetFont()->m_original;
			backdrop(7,243,287);
			status = text(labelDesc,8,243,282,"");
			status->SetTextClr(0xFFDBCCAE);
			if(!parent->FindKid(ID_CTRLINST_BTN_SHOW_CAUTION15))
			{
				text(labelDesc,8,362,282,"Seskup\355 p\370\355\232ery se stejn\375m jm\351nem.")->SetTextClr(0xFFDBCCAE);
				text(labelDesc,8,377,282,"Vy\232\232\355 s\355la spoj\355 i vzd\341len\354j\232\355 skupiny.")->SetTextClr(0xFFDBCCAE);
			}
			ShowComponent(FALSE);
		}

		void ShowComponent(BOOL visible) override
		{
			if(visible && !IsVisible())
			{
				pending = -1;
				status->m_strText = "Zm\354ny p\355sma plat\355 po restartu.";
				loadFont();
			}
			ITInnerFrame::ShowComponent(visible);
			if(visible) RequestInfo();
		}

		void ResetInfo() override { RequestInfo(); }
		void RequestInfo() override
		{
			const bool group = CTClientGame::m_bGroupMonNames != 0;
			buttons[Group]->m_strText = group ? "Zapnuto" : "Vypnuto";
			buttons[Near]->m_strText.Format("%.0f jednotek",CTClientGame::m_fGroupMonNamesNear);
			buttons[Ratio]->m_strText.Format("%.0f %%",100*CTClientGame::m_fGroupMonNamesRatio);
			buttons[Face]->m_strText = face.IsEmpty() ? "Hern\355" : (LPCSTR)face;
			buttons[Size]->m_strText.Format("%u %%",size);
			buttons[Smooth]->m_strText = smooth ? "Zapnuto" : "Vypnuto";
			buttons[Chat]->m_strText = pending == Chat ? "Zru\232it" : "Obnovit chat";
			buttons[Panels]->m_strText = pending == Panels ? "Zru\232it" : "Obnovit panely";
			labels[Confirm]->m_strText = pending == Chat ? "Obnovit chat?" : pending == Panels ? "Vr\341tit panely?" : "Rozlo\236en\355";
			buttons[Confirm]->m_strText = pending >= 0 ? "Potvrdit" : "Vyber akci";
			for(int i=0; i<Count; ++i)
			{
				const bool enabled = i == FontSave ? dirty : i == Confirm ? pending >= 0 :
					(i == Near || i == Ratio) ? group : true;
				buttons[i]->EnableComponent(enabled);
				buttons[i]->SetTextClr(!enabled ? 0xFF948E84 : i == Confirm ? 0xFFFFB45C : 0xFFFFFFFF);
				if(labels[i]) labels[i]->SetTextClr(enabled ? 0xFFFFEF87 : 0xFF948E84);
				if(i >= Near && i < Smooth)
					for(auto* arrow : arrows[i]) arrow->SetTextClr(enabled ? 0xFFEED195 : 0xFF796F63);
			}
		}

		void OnLButtonDown(UINT flags, CPoint pt) override
		{
			if(!CanProcess()) return;
			for(int i=0; i<Count; ++i)
			{
				auto* button = buttons[i];
				if(!button->CanProcess() || !button->HitTest(pt)) continue;
				ITInnerFrame::OnLButtonDown(flags,pt);
				CRect rect;
				button->GetComponentRect(&rect);
				button->ComponentToScreen(&rect);
				const bool next = pt.x >= rect.CenterPoint().x;
				if(i == Confirm)
				{
					if(pending < 0) return;
					if(pending == Chat) CTClientGame::m_pChatFrame->LoadSetting(TRUE);
					else CTClientWnd::GetInstance()->RestorePanelPositions();
					status->m_strText = pending == Chat ? "Chat obnoven." : "Panely obnoveny.";
					pending = -1;
				}
				else if(i == Panels || i == Chat)
				{
					pending = pending == i ? -1 : i;
					status->m_strText = pending == Chat ? "Obnov\355 okna, karty a filtry chatu." :
						pending == Panels ? "P\370esune panely na p\371vodn\355 m\355sta." : "Obnoven\355 zru\232eno.";
				}
				else
				{
					pending = -1;
					if(i <= Ratio)
					{
						editGrouping(i,next);
						status->m_strText = dirty ? "Ulo\236 p\355smo pro p\370\355\232t\355 spu\232t\354n\355 hry." : "Seskupen\355 se m\354n\355 ihned.";
					}
					else editFont(i,next);
				}
				RequestInfo();
				return;
			}
		}
	};
}

void CTSettingFrame::LoadGraphicsOptions()
{
	auto& o = GraphicsOptions();
	const char* profile = getenv("TCLIENT_GRAPHICS");
	// The measurement launcher prefers modern only until a mode has been saved.
	o.modern = bounded("Modern", profile && !strcmp(profile,"preferred"), 1) != 0;
	if(profile && !strcmp(profile,"modern")) o.modern = true;
	if(profile && !strcmp(profile,"classic")) o.modern = false;
	o.fps = readChoice("FPS", limits, 0);
	o.exposure = bounded("Exposure",100,150,50);
	auto& q = o.custom;
	// Migrate the 4.8 switches if the corresponding quality key is absent.
	q.shadows = bounded("ShadowQuality", bounded("CSM",1,1) ? 3 : 0,3);
	q.distance = readChoice("ShadowDistance",distances,76);
	q.occlusion = bounded("AOQuality", bounded("SSAO",1,1) ? 3 : 0,3);
	q.water = bounded("WaterQuality", bounded("Water",1,1) ? 2 : 0,2);
	const unsigned wind = bounded("WindPercent",100,150);
	q.wind = bounded("WindLevel", !bounded("Wind",1,1) ? 0 : wind < 100 ? 1 : wind > 100 ? 3 : 2,3);
	q.aa = bounded("FXAA",1,2); // Retain the 4.8-4.10 off / FXAA values.
	q.bloom = bounded("Glow", bounded("Bloom",1,1) ? bounded("BloomPercent",100,150) : 0,150);
	const bool original = q.shadows == 3 && q.distance == 76 && q.occlusion == 3 &&
		q.water == 2 && q.wind == 2 && q.aa == 1 && q.bloom == 100;
	o.profile = bounded("Profile", original ? Options::Ultra : Options::Custom, Options::Custom);
}

void CTSettingFrame::AddGraphicsTab(FRAMEDESC_SHAREDPTR systemDesc)
{
	for(auto it=GetFirstKidsFinder(); !EndOfKids(it); )
	{
		auto* child = GetNextKid(it);
		for(auto command : child->m_menu)
			if(command == GM_INIT_UI) m_legacyReset = child;
	}
	auto* game = static_cast<TButton*>(FindKid(ID_CTRLINST_TAB_GAME));
	auto* system = static_cast<TButton*>(FindKid(ID_CTRLINST_TAB_SYSTEM));
	auto* graphics = new TButton(this, system->m_pDESC);
	graphics->m_id = GetUniqueID();
	graphics->m_strText = "Grafika";
	clearCommands(graphics);
	AddKid(graphics);

	auto* ui = new TButton(this, system->m_pDESC);
	ui->m_id = GetUniqueID();
	ui->m_strText = "Rozhran\355";
	clearCommands(ui);
	AddKid(ui);

	// Fit four tabs in the same strip. Scale only the background sprites,
	// keeping text and hit rectangles at native resolution.
	int x = 15;
	for(auto* tab : {game, system, graphics, ui})
	{
		tab->MoveComponent(CPoint(x, 435));
		resizeButton(tab, 69);
		x += 73;
	}
	AddFrame(new CTGraphicsSettingFrame(this, systemDesc), graphics->m_id);
	AddFrame(new CTInterfaceSettingFrame(this, systemDesc), ui->m_id);
}
