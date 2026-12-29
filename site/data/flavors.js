import { flavorDrum } from './flavor-drum.js';
import { flavorDub } from './flavor-dub.js';

/**
 * Flavor Registry — adding a new takt firmware flavor only requires creating
 * a new data module (e.g. flavor-fm.js) and adding it to this array.
 */
export const FLAVORS = [flavorDrum, flavorDub];

export function getFlavorById(id) {
  return FLAVORS.find((flavor) => flavor.id === id) || FLAVORS[0];
}
