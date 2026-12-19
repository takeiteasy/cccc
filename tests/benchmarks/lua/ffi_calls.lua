local total = 0
for i = 0, 1000000 - 1 do
    local n = #string.format("%d", i)
    total = total + n + n
    total = total + math.floor(math.sqrt(i))
end

print(string.format("result: %d", total))
os.exit(42)
