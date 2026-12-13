#pragma once

class CTSettingFrame : public CTFrameGroupBase
{
public:
	CTSettingFrame(TComponent* pParent, FRAMEDESC_SHAREDPTR pDesc, DWORD dwInnerPosID);
	virtual ~CTSettingFrame();
	virtual void OnLButtonDown(UINT nFlags, CPoint pt);
	void UpdateUI();
	void RequestInfo() override;
	TComponent* m_legacyReset = nullptr;
	static void LoadGraphicsOptions();
	void AddGraphicsTab(FRAMEDESC_SHAREDPTR systemDesc);
	TButton* m_pBTN_SHOW_CAUTION15;
};