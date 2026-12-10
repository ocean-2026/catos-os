
artifacts/cc-bootstrap/20261210-1500-0057/cases/SW-unfixed.bin:     file format binary


Disassembly of section .data:

02000000 <.data>:
 2000000:	e9 99 00 00 00       	jmp    0x200009e
 2000005:	55                   	push   %ebp
 2000006:	89 e5                	mov    %esp,%ebp
 2000008:	81 ec 10 00 00 00    	sub    $0x10,%esp
 200000e:	8d 85 08 00 00 00    	lea    0x8(%ebp),%eax
 2000014:	8b 00                	mov    (%eax),%eax
 2000016:	50                   	push   %eax
 2000017:	8b 04 24             	mov    (%esp),%eax
 200001a:	3d 01 00 00 00       	cmp    $0x1,%eax
 200001f:	0f 85 00 00 00 00    	jne    0x2000025
 2000025:	8b 04 24             	mov    (%esp),%eax
 2000028:	3d 02 00 00 00       	cmp    $0x2,%eax
 200002d:	0f 85 09 00 00 00    	jne    0x200003c
 2000033:	b8 0a 00 00 00       	mov    $0xa,%eax
 2000038:	89 ec                	mov    %ebp,%esp
 200003a:	5d                   	pop    %ebp
 200003b:	c3                   	ret    
 200003c:	8b 04 24             	mov    (%esp),%eax
 200003f:	3d 03 00 00 00       	cmp    $0x3,%eax
 2000044:	0f 85 09 00 00 00    	jne    0x2000053
 200004a:	b8 14 00 00 00       	mov    $0x14,%eax
 200004f:	89 ec                	mov    %ebp,%esp
 2000051:	5d                   	pop    %ebp
 2000052:	c3                   	ret    
 2000053:	8b 04 24             	mov    (%esp),%eax
 2000056:	3d 04 00 00 00       	cmp    $0x4,%eax
 200005b:	0f 85 00 00 00 00    	jne    0x2000061
 2000061:	8b 04 24             	mov    (%esp),%eax
 2000064:	3d 05 00 00 00       	cmp    $0x5,%eax
 2000069:	0f 85 00 00 00 00    	jne    0x200006f
 200006f:	8b 04 24             	mov    (%esp),%eax
 2000072:	3d 06 00 00 00       	cmp    $0x6,%eax
 2000077:	0f 85 09 00 00 00    	jne    0x2000086
 200007d:	b8 1e 00 00 00       	mov    $0x1e,%eax
 2000082:	89 ec                	mov    %ebp,%esp
 2000084:	5d                   	pop    %ebp
 2000085:	c3                   	ret    
 2000086:	81 c4 04 00 00 00    	add    $0x4,%esp
 200008c:	b8 63 00 00 00       	mov    $0x63,%eax
 2000091:	89 ec                	mov    %ebp,%esp
 2000093:	5d                   	pop    %ebp
 2000094:	c3                   	ret    
 2000095:	b8 00 00 00 00       	mov    $0x0,%eax
 200009a:	89 ec                	mov    %ebp,%esp
 200009c:	5d                   	pop    %ebp
 200009d:	c3                   	ret    
 200009e:	55                   	push   %ebp
 200009f:	89 e5                	mov    %esp,%ebp
 20000a1:	81 ec 00 00 00 00    	sub    $0x0,%esp
 20000a7:	b8 01 00 00 00       	mov    $0x1,%eax
 20000ac:	50                   	push   %eax
 20000ad:	e8 53 ff ff ff       	call   0x2000005
 20000b2:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000b8:	50                   	push   %eax
 20000b9:	b8 02 00 00 00       	mov    $0x2,%eax
 20000be:	50                   	push   %eax
 20000bf:	e8 41 ff ff ff       	call   0x2000005
 20000c4:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000ca:	59                   	pop    %ecx
 20000cb:	01 c8                	add    %ecx,%eax
 20000cd:	50                   	push   %eax
 20000ce:	b8 03 00 00 00       	mov    $0x3,%eax
 20000d3:	50                   	push   %eax
 20000d4:	e8 2c ff ff ff       	call   0x2000005
 20000d9:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000df:	59                   	pop    %ecx
 20000e0:	01 c8                	add    %ecx,%eax
 20000e2:	50                   	push   %eax
 20000e3:	b8 04 00 00 00       	mov    $0x4,%eax
 20000e8:	50                   	push   %eax
 20000e9:	e8 17 ff ff ff       	call   0x2000005
 20000ee:	81 c4 04 00 00 00    	add    $0x4,%esp
 20000f4:	59                   	pop    %ecx
 20000f5:	01 c8                	add    %ecx,%eax
 20000f7:	50                   	push   %eax
 20000f8:	b8 06 00 00 00       	mov    $0x6,%eax
 20000fd:	50                   	push   %eax
 20000fe:	e8 02 ff ff ff       	call   0x2000005
 2000103:	81 c4 04 00 00 00    	add    $0x4,%esp
 2000109:	59                   	pop    %ecx
 200010a:	01 c8                	add    %ecx,%eax
 200010c:	50                   	push   %eax
 200010d:	b8 09 00 00 00       	mov    $0x9,%eax
 2000112:	50                   	push   %eax
 2000113:	e8 ed fe ff ff       	call   0x2000005
 2000118:	81 c4 04 00 00 00    	add    $0x4,%esp
 200011e:	59                   	pop    %ecx
 200011f:	01 c8                	add    %ecx,%eax
 2000121:	89 ec                	mov    %ebp,%esp
 2000123:	5d                   	pop    %ebp
 2000124:	c3                   	ret    
 2000125:	b8 00 00 00 00       	mov    $0x0,%eax
 200012a:	89 ec                	mov    %ebp,%esp
 200012c:	5d                   	pop    %ebp
 200012d:	c3                   	ret    
 200012e:	00 00                	add    %al,(%eax)
	...
