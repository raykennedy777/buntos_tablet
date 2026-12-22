#include <security/pam_appl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int asked;
static int conv(int n, const struct pam_message **m, struct pam_response **r, void *d){*r=calloc(n,sizeof **r);for(int i=0;i<n;i++)if(m[i]->msg_style==PAM_PROMPT_ECHO_OFF){asked++;(*r)[i].resp=strdup("wrong");}return 0;}
int main(int c,char**v){struct pam_conv k={conv,0};pam_handle_t*h;pam_start("fp-test",v[1],&k,&h);int a=pam_authenticate(h,0),b=pam_acct_mgmt(h,0),s=pam_setcred(h,PAM_ESTABLISH_CRED);printf("auth %d acct %d setcred %d password-prompts %d\n",a,b,s,asked);pam_end(h,s);return a;}
