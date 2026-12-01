"""The exe's RNG (0x43d0c8, FS2 0x4605f4 / FS1 0x44efb8): three Wichmann-Hill words.  calls(init, final) = number of rand() calls that
turn the initial triple into the final one (None when more than `limit`)."""


def step(s):
    x, y, z = s
    x = 171 * (x % 177) - 2 * (x // 177)
    if x < 0:
        x += 30269
    y = 172 * (y % 176) - 35 * (y // 176)
    if y < 0:
        y += 30307
    z = 170 * (z % 178) - 63 * (z // 178)
    if z < 0:
        z += 30323
    return (x, y, z)


def calls(init, final, limit=20000):
    s = tuple(init)
    for n in range(limit + 1):
        if s == tuple(final):
            return n
        s = step(s)
    return None


def rolls(init, n, mod=100):
    s = tuple(init)
    out = []
    for _ in range(n):
        s = step(s)
        out.append(sum(s) % mod)
    return out


if __name__ == '__main__':
    import sys
    v = list(map(int, sys.argv[1:7]))
    print(calls(v[:3], v[3:]))
