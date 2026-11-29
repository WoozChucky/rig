break 'table_set(K = string, V = int)'
run
bt 2
whatis *table
info types Table(
print *key
delete
break 'hash(T = string)'
continue
bt 2
print *key
delete
break 'sort(T = int)'
continue
print items.count
break 'min(T = u8)'
continue
bt 1
finish
break 'sqrt(T = float64)'
continue
bt 1
print x
break 'binary_search(T = int, K = int)'
continue
bt 1
print key
continue
