BITS 64
DEFAULT REL

%define RETURN_PLACEHOLDER      0x314e525554455252 ; RRETURN1
%define SUSPEND_PLACEHOLDER     0x3150535553595350 ; PSYSUSP1
%define SUSPEND_RETURN          0x3154455253555350 ; PSUSRET1
%define OPEN_PLACEHOLDER        0x314e45504f564552 ; REVOPEN1
%define CLEAR_PLACEHOLDER       0x31524c4346564552 ; REVFCLR1
%define SET_PLACEHOLDER         0x3154455346564552 ; REVFSET1
%define WAIT_PLACEHOLDER        0x3154494157564552 ; REVWAIT1
%define CLOSE_PLACEHOLDER       0x3145534f4c564552 ; REVLOSE1

; Replaces the first 13 bytes of forceResumeAllApps. The original prologue is
; executed only after the loader-side manager has acknowledged the resume.
ppr_resume_hook:
    sub rsp, 8
    mov r10d, 1
    call event_gate
    add rsp, 8
    test eax, eax
    jnz .deny
    push rbp
    mov rbp, rsp
    push r15
    push r14
    push r13
    push r12
    push rbx
    mov r11, RETURN_PLACEHOLDER
    jmp r11
.deny:
    ret
    db 0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00

; The installer finds this marker and redirects the SysCore suspend import to
; the entry immediately following it.
dq 0x3152544e45505350             ; PSPENTR1
ppr_suspend_hook:
    mov r11, SUSPEND_RETURN
    cmp [rsp], r11
    jne native_suspend
    push rbx
    mov r10d, 0x20
    call event_gate
    test eax, eax
    jnz .skip_native
    call native_suspend
    mov ebx, eax
    test eax, eax
    jns .done
    mov r10d, 0x40
    call event_gate
    jmp .done
.skip_native:
    xor ebx, ebx
.done:
    mov eax, ebx
    pop rbx
    ret

native_suspend:
    mov r11, SUSPEND_PLACEHOLDER
    jmp r11

; r10d is one of the KstuffPprResume request bits: resume=1, suspend=0x20,
; native suspend failure=0x40. Returns zero only when the manager publishes a
; matching completion response.
event_gate:
    push rbp
    mov rbp, rsp
    push rbx
    push r12
    push rdi
    push rsi
    push rdx
    push rcx
    push r8
    push r9
    sub rsp, 0x40
    mov [rsp + 0x18], r10d
    mov dword [rsp + 0x14], 0x004c4b40
    cmp r10d, 1
    jne .name_ready
    mov dword [rsp + 0x14], 0x03938700
.name_ready:
    mov rax, 0x705066667574734b
    mov [rsp + 0x20], rax
    mov rax, 0x00656d7573655272
    mov [rsp + 0x28], rax
    lea rdi, [rsp]
    lea rsi, [rsp + 0x20]
    mov r11, OPEN_PLACEHOLDER
    call r11
    test eax, eax
    jnz .open_failed
    mov rbx, [rsp]
    mov r12d, 0x80020005
    mov eax, [rsp + 0x14]
    mov [rsp + 0x10], eax
    mov rdi, rbx
    mov esi, 0x10
    mov edx, 1
    lea rcx, [rsp + 8]
    lea r8, [rsp + 0x10]
    mov r11, WAIT_PLACEHOLDER
    call r11
    test eax, eax
    jnz .close
    mov rdi, rbx
    mov rsi, -0x1f
    mov r11, CLEAR_PLACEHOLDER
    call r11
    test eax, eax
    jnz .close
    mov rdi, rbx
    mov esi, [rsp + 0x18]
    mov r11, SET_PLACEHOLDER
    call r11
    test eax, eax
    jnz .restore_working
    mov eax, [rsp + 0x14]
    mov [rsp + 0x10], eax
    mov qword [rsp + 8], 0
    mov rdi, rbx
    mov esi, 8
    mov edx, 1
    lea rcx, [rsp + 8]
    lea r8, [rsp + 0x10]
    mov r11, WAIT_PLACEHOLDER
    call r11
    test eax, eax
    jnz .close
    mov eax, [rsp + 8]
    and eax, 0x1e
    cmp eax, 0x1a
    jne .close
    xor r12d, r12d
    jmp .close
.restore_working:
    mov rdi, rbx
    mov esi, 0x10
    mov r11, SET_PLACEHOLDER
    call r11
.close:
    mov rdi, rbx
    mov r11, CLOSE_PLACEHOLDER
    call r11
    mov eax, r12d
    jmp .return
.open_failed:
    mov eax, 0x80020005
.return:
    add rsp, 0x40
    pop r9
    pop r8
    pop rcx
    pop rdx
    pop rsi
    pop rdi
    pop r12
    pop rbx
    pop rbp
    ret
