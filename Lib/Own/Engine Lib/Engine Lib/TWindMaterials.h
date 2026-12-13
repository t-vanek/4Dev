#pragma once

// Source IDs from Game/Index/{0,1,2}_TClientS.IDX, shared by all texture
// detail levels. Only reviewed foliage images, never whole packs: NatureBG
// also contains bark, ropes and solid branches. Unknown and mixed materials
// stay rigid. Classification happens once when linking the texture index.
constexpr bool IsWindFoliage(unsigned int id)
{
	switch(id)
	{
	// NatureBG
	case 0x001E954F: case 0x001E9555: case 0x001E9651: case 0x001E9655:
	case 0x001E9656: case 0x001E9724: case 0x001E9725: case 0x001E9726:
	case 0x001E9729: case 0x001E979E: case 0x001E97BD: case 0x001E97DA:
	case 0x001E97DB: case 0x001E9842: case 0x001E9845: case 0x001E9846:
	case 0x001E985D: case 0x001EC040: case 0x001EC055: case 0x001EC05A:
	case 0x001EC05B: case 0x001EC05D: case 0x001EC05E: case 0x001EC05F:
	case 0x001EC061: case 0x001EC0DA: case 0x001EC0DB: case 0x001EC0E0:
	case 0x001EC0E1: case 0x001EC0E3: case 0x002355C9: case 0x002355CB:
	case 0x002355CC: case 0x002355E5: case 0x002355E6: case 0x002356F0:
	case 0x002356F1: case 0x0023582F: case 0x00235830: case 0x00235833:
	case 0x0023584E: case 0x00235A8F: case 0x00235A91: case 0x00235A93:
	case 0x00235A96: case 0x00235A99: case 0x00235A9A: case 0x00235AA0:
	case 0x00235AA8: case 0x00235AAA: case 0x00235B65: case 0x00235B66:
	case 0x00235C95: case 0x00235C96: case 0x00235D3A: case 0x00235D3E:
	case 0x00235D4F: case 0x00235D54: case 0x00235D77: case 0x00235D78:
	case 0x00235D7D: case 0x00235D7E: case 0x00235D81: case 0x00235DEB:
	case 0x00235F7D: case 0x00236020: case 0x002360C1: case 0x002360C2:
	case 0x002360C3: case 0x002360C7: case 0x002360C9: case 0x002360CA:
	case 0x00236128: case 0x0023616B: case 0x0023616C: case 0x0023617F:
	case 0x0023630E: case 0x00236312: case 0x0023636E: case 0x089E5990:
	case 0x089E5991: case 0x3B8F1B06: case 0x3B8F1B3E: case 0x3B8F1B40:
	case 0x3B8F1B42: case 0x3B8F1B62: case 0x3B8F22A3:
	// EtcBG
	case 0x00235598: case 0x00236383: case 0x00236384: case 0x00236385:
	// CraxiBG
	case 0x001E986D: case 0x001E986E: case 0x001EC170: case 0x001EC171:
	// siege
	case 0x3B8F1450:
		return true;
	default:
		return false;
	}
}
