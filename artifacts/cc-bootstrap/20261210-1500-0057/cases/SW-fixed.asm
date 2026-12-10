
artifacts/cc-bootstrap/20261210-1500-0057/cases/SW-fixed.bin:     file format binary


Disassembly of section .data:

02000000 <.data>:
 2000000:	e9 b7 00 00 00       	jmp    0x20000bc
 2000005:	55                   	push   %ebp
 2000006:	89 e5                	mov    %esp,%ebp
 2000008:	81 ec 10 00 00 00    	sub    $0x10,%esp
 200000e:	8d 85 08 00 00 00    	lea    0x8(%ebp),%eax
 2000014:	8b 00                	mov    (%eax),%eax
 2000016:	50                   	push   %eax
 2000017:	8b 04 24             	mov    (%esp),%eax
 200001a:	3d 01 00 00 00       	cmp    $0x1,%eax
 200001f:	0f 84 18 00 00 00    	je     0x200003d
 2000025:	e9 00 00 00 00       	jmp    0x200002a
 200002a:	8b 04 24             	mov    (%esp),%eax
 200002d:	3d 02 00 00 00       	cmp    $0x2,%eax
 2000032:	0f 84 05 00 00 00    	je     0x200003d
 2000038:	e9 09 00 00 00       	jmp    0x2000046
 200003d:	b8 0a 00 00 00       	mov    $0xa,%eax
 2000042:	89 ec                	mov    %ebp,%esp
 2000044:	5d                   	pop    %ebp
 2000045:	c3                   	ret    
 2000046:	8b 04 24             	mov    (%esp),%eax
 2000049:	3d 03 00 00 00       	cmp    $0x3,%eax
 200004e:	0f 84 05 00 00 00    	je     0x2000059
 2000054:	e9 09 00 00 00       	jmp    0x2000062
 2000059:	b8 14 00 00 00       	mov    $0x14,%eax
 200005e:	89 ec                	mov    %ebp,%esp
 2000060:	5d                   	pop    %ebp
 2000061:	c3                   	ret    
 2000062:	8b 04 24             	mov    (%esp),%eax
 2000065:	3d 04 00 00 00       	cmp    $0x4,%eax
 200006a:	0f 84 2b 00 00 00    	je     0x200009b
 2000070:	e9 00 00 00 00       	jmp    0x2000075
 2000075:	8b 04 24             	mov    (%esp),%eax
 2000078:	3d 05 00 00 00       	cmp    $0x5,%eax
 200007d:	0f 84 18 00 00 00    	je     0x200009b
 2000083:	e9 00 00 00 00       	jmp    0x2000088
 2000088:	8b 04 24             	mov    (%esp),%eax
 200008b:	3d 06 00 00 00       	cmp    $0x6,%eax
 2000090:	0f 84 05 00 00 00    	je     0x200009b
 2000096:	e9 09 00 00 00       	jmp    0x20000a4
 200009b:	b8 1e 00 00 00       	mov    $0x1e,%eax
 20000a0:	89 ec                	mov    %ebp,%esp
 20000a2:	5d                   	pop    %ebp
 20000a3:	c3                   	ret    
 20000a4:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000aa:	b8 63 00 00 00       	mov    $0x63,%eax
 20000af:	89 ec                	mov    %ebp,%esp
 20000b1:	5d                   	pop    %ebp
 20000b2:	c3                   	ret    
 20000b3:	b8 00 00 00 00       	mov    $0x0,%eax
 20000b8:	89 ec                	mov    %ebp,%esp
 20000ba:	5d                   	pop    %ebp
 20000bb:	c3                   	ret    
 20000bc:	55                   	push   %ebp
 20000bd:	89 e5                	mov    %esp,%ebp
 20000bf:	81 ec 00 00 00 00    	sub    $0x0,%esp
 20000c5:	b8 01 00 00 00       	mov    $0x1,%eax
 20000ca:	50                   	push   %eax
 20000cb:	e8 35 ff ff ff       	call   0x2000005
 20000d0:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000d6:	50                   	push   %eax
 20000d7:	b8 02 00 00 00       	mov    $0x2,%eax
 20000dc:	50                   	push   %eax
 20000dd:	e8 23 ff ff ff       	call   0x2000005
 20000e2:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000e8:	59                   	pop    %ecx
 20000e9:	01 c8                	add    %ecx,%eax
 20000eb:	50                   	push   %eax
 20000ec:	b8 03 00 00 00       	mov    $0x3,%eax
 20000f1:	50                   	push   %eax
 20000f2:	e8 0e ff ff ff       	call   0x2000005
 20000f7:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000fd:	59                   	pop    %ecx
 20000fe:	01 c8                	add    %ecx,%eax
 2000100:	50                   	push   %eax
 2000101:	b8 04 00 00 00       	mov    $0x4,%eax
 2000106:	50                   	push   %eax
 2000107:	e8 f9 fe ff ff       	call   0x2000005
 200010c:	81 c4 04 00 00 00    	add    $0x4,%esp
 2000112:	59                   	pop    %ecx
 2000113:	01 c8                	add    %ecx,%eax
 2000115:	50                   	push   %eax
 2000116:	b8 06 00 00 00       	mov    $0x6,%eax
 200011b:	50                   	push   %eax
 200011c:	e8 e4 fe ff ff       	call   0x2000005
 2000121:	81 c4 04 00 00 00    	add    $0x4,%esp
 2000127:	59                   	pop    %ecx
 2000128:	01 c8                	add    %ecx,%eax
 200012a:	50                   	push   %eax
 200012b:	b8 09 00 00 00       	mov    $0x9,%eax
 2000130:	50                   	push   %eax
 2000131:	e8 cf fe ff ff       	call   0x2000005
 2000136:	81 c4 04 00 00 00    	add    $0x4,%esp
 200013c:	59                   	pop    %ecx
 200013d:	01 c8                	add    %ecx,%eax
 200013f:	89 ec                	mov    %ebp,%esp
 2000141:	5d                   	pop    %ebp
 2000142:	c3                   	ret    
 2000143:	b8 00 00 00 00       	mov    $0x0,%eax
 2000148:	89 ec                	mov    %ebp,%esp
 200014a:	5d                   	pop    %ebp
 200014b:	c3                   	ret    
 200014c:	00 00                	add    %al,(%eax)
	...
