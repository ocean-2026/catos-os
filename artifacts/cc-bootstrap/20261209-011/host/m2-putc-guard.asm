02000000 <.data>:
 2000000:	e9 89 00 00 00       	jmp    0x200008e
 2000005:	55                   	push   %ebp
 2000006:	89 e5                	mov    %esp,%ebp
 2000008:	81 ec 10 00 00 00    	sub    $0x10,%esp
 200000e:	8d 85 10 00 00 00    	lea    0x10(%ebp),%eax
 2000014:	8b 00                	mov    (%eax),%eax
 2000016:	8b 00                	mov    (%eax),%eax
 2000018:	50                   	push   %eax
 2000019:	8d 85 14 00 00 00    	lea    0x14(%ebp),%eax
 200001f:	8b 00                	mov    (%eax),%eax
 2000021:	59                   	pop    %ecx
 2000022:	39 c1                	cmp    %eax,%ecx
 2000024:	0f 9d c0             	setge  %al
 2000027:	0f b6 c0             	movzbl %al,%eax
 200002a:	85 c0                	test   %eax,%eax
 200002c:	0f 84 09 00 00 00    	je     0x200003b
 2000032:	b8 00 00 00 00       	mov    $0x0,%eax
