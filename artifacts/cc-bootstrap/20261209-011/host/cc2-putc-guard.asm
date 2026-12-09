 20067c8:	55                   	push   %ebp
 20067c9:	89 e5                	mov    %esp,%ebp
 20067cb:	81 ec 10 00 00 00    	sub    $0x10,%esp
 20067d1:	8d 85 10 00 00 00    	lea    0x10(%ebp),%eax
 20067d7:	8b 00                	mov    (%eax),%eax
 20067d9:	50                   	push   %eax
 20067da:	8d 85 14 00 00 00    	lea    0x14(%ebp),%eax
 20067e0:	8b 00                	mov    (%eax),%eax
 20067e2:	59                   	pop    %ecx
 20067e3:	39 c1                	cmp    %eax,%ecx
 20067e5:	0f 9d c0             	setge  %al
 20067e8:	0f b6 c0             	movzbl %al,%eax
 20067eb:	85 c0                	test   %eax,%eax
 20067ed:	0f 84 1a 00 00 00    	je     0x200680d
 20067f3:	b8 04 a9 02 02       	mov    $0x202a904,%eax
 20067f8:	50                   	push   %eax
 20067f9:	e8 b3 ac ff ff       	call   0x20014b1
 20067fe:	81 c4 04 00 00 00    	add    $0x4,%esp
 2006804:	b8 00 00 00 00       	mov    $0x0,%eax
 2006809:	89 ec                	mov    %ebp,%esp
 200680b:	5d                   	pop    %ebp
 200680c:	c3                   	ret    
 200680d:	8d 85 0c 00 00 00    	lea    0xc(%ebp),%eax
 2006813:	8b 00                	mov    (%eax),%eax
