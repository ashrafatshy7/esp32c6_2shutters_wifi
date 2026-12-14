// Cryptographically secure random bytes (expo-crypto: SecRandomCopyBytes / SecureRandom).
import { getRandomBytes } from 'expo-crypto';
import { toHex } from './hmac';

export function randomBytes(n: number): Uint8Array {
  return getRandomBytes(n);
}

export function randomHex(bytes: number): string {
  return toHex(randomBytes(bytes));
}
