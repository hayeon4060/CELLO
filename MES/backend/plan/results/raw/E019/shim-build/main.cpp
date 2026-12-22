#include "Misc/AutomationTest.h"
int main(){int e=0;for(auto*t:FAutomationTestBase::All()){t->RunTest("");printf("== %s 검사 %d 오류 %d 경고 %d\n",t->N.c_str(),t->C,t->E,t->W);e+=t->E;}return e!=0;}
