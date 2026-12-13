"""Compile the actual entry latch and scene dispatch; no renderer or game automation."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[2]
HARNESS=r'''#include <stdexcept>
#include <iostream>
using BYTE=unsigned char;using WORD=unsigned short;
constexpr BYTE FALSE=0,TRUE=1,TCONTRY_D=0,TCONTRY_C=1,TCONTRY_B=2,TCONTRY_PEACE=4;
constexpr WORD TUTORIAL_MAPID=2010,TSTART_D_CHAR_DIR=1,TSTART_C_CHAR_DIR=2,TSTART_B_CHAR_DIR=3,TSTART_P_CHAR_DIR=4;
constexpr int TSCENE_SCRIPT_DEFUGEL_ENTER=1,TSCENE_SCRIPT_CRAXION_ENTER=2,TSCENE_SCRIPT_BROIR_ENTER=3,TSCENE_SCRIPT_PEACE_ENTER=4;
#define INT int
struct Char{BYTE m_bContryID=4;WORD m_wDIR=0;int m_nDIR=0;};
struct Map{WORD m_wMapID=0;};struct Scene{int calls=0,last=0;bool IsRunning(){return false;}void StartScene(void*,void*,int n){calls++;last=n;}};
struct CTClientGame{BYTE m_bFirstConnect=1;Char storage;Char* m_pMainChar=&storage;Map m_vMAP;Scene m_vTSCENE_PLAYER;void* m_pDevice=nullptr;void* m_pRES=nullptr;void DoEventFirstConnect();void InitialEntry();
 BYTE m_bGHOST=0;
 void TraceTeleportState(const char*,Char*,BYTE,WORD){}
 void Portal(Char* pTOBJ){__PORTAL__}
};
__HELPER__
__DISPATCH__
void CTClientGame::InitialEntry(){__ENTRY__}
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(){try{
 for(BYTE country: {TCONTRY_D,TCONTRY_C,TCONTRY_B,TCONTRY_PEACE})
 for(WORD map: {WORD(0),WORD(7),WORD(501)})
 for(BYTE flag: {BYTE(0),BYTE(1),BYTE(2)}){
  CTClientGame game;game.storage.m_bContryID=country;
  for(int login=0;login<2;login++){
   game.m_vMAP.m_wMapID=map;game.m_bFirstConnect=flag;game.InitialEntry();
   require(!game.m_bFirstConnect,"Playable map retained pending first-entry scene");
   game.Portal(game.m_pMainChar);game.m_vMAP.m_wMapID=0;game.Portal(game.m_pMainChar);
   require(!game.m_vTSCENE_PLAYER.calls,"Ordinary portal started the camera");
  }
 }
 for(BYTE flag: {BYTE(0),BYTE(1),BYTE(2)}){
  CTClientGame game;game.m_vMAP.m_wMapID=TUTORIAL_MAPID;
  game.m_bFirstConnect=flag;game.InitialEntry();
  game.Portal(game.m_pMainChar);
  require(game.m_bFirstConnect==flag&&!game.m_vTSCENE_PLAYER.calls,"Tutorial flag was consumed");
  game.m_vMAP.m_wMapID=0;game.Portal(game.m_pMainChar);game.Portal(game.m_pMainChar);
  require(game.m_vTSCENE_PLAYER.calls==(flag?1:0),"Unexpected number of tutorial exit intros");
 }
 CTClientGame game;Char pet;
 game.storage.m_bContryID=TCONTRY_D;game.m_bFirstConnect=TRUE;
 game.Portal(&pet);require(game.m_bFirstConnect&&!game.m_vTSCENE_PLAYER.calls,"Pet teleport consumed player event");
 game.Portal(game.m_pMainChar);game.Portal(game.m_pMainChar);
 require(game.m_vTSCENE_PLAYER.calls==1&&game.m_vTSCENE_PLAYER.last==TSCENE_SCRIPT_DEFUGEL_ENTER,"Country intro did not run exactly once");
 std::cout<<"Ordinary and repeated portals, reconnect, pet transfer, tutorial and country change validated\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
'''

@unittest.skipUnless(shutil.which('cl'),'Run in a Visual Studio developer shell')
class GorIntroTests(unittest.TestCase):
    def test_portals_do_not_replay_start_act(self):
        source=(ROOT/'Client/TClient/CSHandler.cpp').read_text(encoding='utf-8-sig')
        start=source.index('static BYTE IntroFlagForInitialEntry(');end=source.index('bool _SortMATCH',start)
        helper=source[start:end]
        start=source.index('m_bFirstConnect = IntroFlagForInitialEntry(',source.index('int CTClientGame::OnCS_CHARINFO_ACK'))
        entry=source[start:source.index(';',start)+1]
        self.assertLess(start,source.index('if(m_bFirstConnect)',start))
        ack=source.split('int CTClientGame::OnCS_TELEPORT_ACK(',1)[1].split('int CTClientGame::OnCS_BEGINTELEPORT_ACK(',1)[0]
        self.assertEqual(ack.count('DoEventFirstConnect();'),1)
        end=ack.index('switch(bObjType)',ack.index('DoEventFirstConnect();'))
        portal=ack[ack.rindex('if(pTOBJ == m_pMainChar)',0,ack.index('DoEventFirstConnect();')):end]
        game=(ROOT/'Client/TClient/TClientGame.cpp').read_text(encoding='latin1')
        start=game.index('void CTClientGame::DoEventFirstConnect()');end=game.index('void CTClientGame::ResetDisplayChallengeInfo()',start)
        dispatch=game[start:end]
        with tempfile.TemporaryDirectory() as folder:
            work=Path(folder)
            for legacy in [True,False]:
                cpp=work/'intro.cpp';exe=work/'intro.exe'
                cpp.write_text(HARNESS.replace('__PORTAL__',portal).replace('__HELPER__',helper).replace('__DISPATCH__',dispatch).replace('__ENTRY__','' if legacy else entry),encoding='utf8')
                build=subprocess.run(['cl','/nologo','/EHsc','/std:c++17',str(cpp),'/Fe:'+str(exe)],cwd=work,capture_output=True,text=True,errors='replace')
                self.assertEqual(0,build.returncode,build.stdout+build.stderr)
                result=subprocess.run([str(exe)],capture_output=True,text=True)
                if legacy:
                    self.assertNotEqual(0,result.returncode);self.assertIn('retained pending',result.stderr)
                else:self.assertEqual(0,result.returncode,result.stderr);print(result.stdout.strip())

if __name__=='__main__':unittest.main()
